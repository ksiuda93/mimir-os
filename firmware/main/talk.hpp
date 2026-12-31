#pragma once
#include <algorithm>
#include <atomic>
#include <cstring>
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "talk_state.hpp"

namespace mimir {
enum Phase { Local, Capture, Waiting, Playing, Failed };
inline std::atomic<int> phase{Local};
inline std::atomic<bool> held{false};
inline std::atomic<uint8_t> touch_signals{0};

inline void request_talk_release() {
    touch_signals.fetch_or(CaptureReleaseSignal);
    held.store(false);
}

inline void request_talk_cancel() {
    touch_signals.fetch_or(CaptureCancelSignal);
    held.store(false);
}

struct Talk {
    static constexpr int limit=16000*20;
    static constexpr int64_t ack_timeout_us=3000000;
    static constexpr int64_t upload_timeout_us=8000000;
    static constexpr int64_t reply_timeout_us=35000000;
    static constexpr int64_t reply_body_timeout_us=10000000;
    int16_t *pcm=nullptr;
    int count=0, cursor=0;
    int64_t until=0;
    CaptureSession capture;
    uint8_t rx_buffer[512]{};
    size_t rx_pos=0, rx_size=0;

    bool pending() const { return capture.pending(); }
    bool cancel_pending() const { return touch_signals.load() & CaptureCancelSignal; }

    void init() {
        usb_serial_jtag_driver_config_t cfg{};
        cfg.tx_buffer_size=8192;
        cfg.rx_buffer_size=8192;
        pcm=static_cast<int16_t*>(heap_caps_malloc(limit*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
        if (!pcm || usb_serial_jtag_driver_install(&cfg)!=ESP_OK) {
            free(pcm);
            pcm=nullptr;
            ESP_LOGE("talk","USB gateway unavailable");
        }
    }
    void reset(int next=Local) {
        if (pcm) memset(pcm,0,limit*2);
        count=cursor=0;
        capture.reset();
        phase=next;
        until=esp_timer_get_time()+1500000;
    }
    void cancel() {
        touch_signals.exchange(0);
        reset();
    }

    using Mute=bool(*)();
    bool read_exact(void *data,size_t size,Mute mute,int64_t deadline) {
        auto p=static_cast<uint8_t*>(data);
        while (size) {
            if (mute() || cancel_pending() || esp_timer_get_time()>=deadline) return false;
            if (rx_pos==rx_size) {
                int n=usb_serial_jtag_read_bytes(rx_buffer,sizeof rx_buffer,pdMS_TO_TICKS(20));
                if (n<0) return false;
                if (n==0) {
                    vTaskDelay(1);
                    continue;
                }
                rx_pos=0;
                rx_size=size_t(n);
            }
            size_t n=std::min(size,rx_size-rx_pos);
            memcpy(p,rx_buffer+rx_pos,n);
            p+=n;
            size-=n;
            rx_pos+=n;
        }
        return !mute() && !cancel_pending() && esp_timer_get_time()<deadline;
    }

    bool transfer(void *data,int size,bool send,Mute mute,int64_t deadline) {
        if (!send) return read_exact(data,size_t(size),mute,deadline);
        auto p=static_cast<uint8_t*>(data);
        while (size>0) {
            if (mute() || cancel_pending() || esp_timer_get_time()>=deadline) return false;
            int n=usb_serial_jtag_write_bytes(p,std::min(size,512),pdMS_TO_TICKS(20));
            if (n<0) return false;
            size-=n;
            p+=n;
            vTaskDelay(1);
        }
        return !mute() && !cancel_pending() && esp_timer_get_time()<deadline;
    }

    bool exchange(Mute mute) {
        phase=Waiting;
        uint32_t id=esp_random();
        auto bytes=reinterpret_cast<uint8_t*>(pcm);
        uint32_t header[]={0x3451494d,id,uint32_t(count*2),esp_rom_crc32_le(0,bytes,count*2)};
        auto deadline=esp_timer_get_time()+ack_timeout_us;
        // Only send PCM after the gateway acknowledges this specific turn.
        auto reader=[this,mute](void *data,size_t size,int64_t until) {
            return read_exact(data,size,mute,until);
        };
        if (!transfer(header,sizeof header,true,mute,deadline) ||
            !receive_gateway_ack(reader,id,limit*2,deadline) ||
            !transfer(bytes,count*2,true,mute,esp_timer_get_time()+upload_timeout_us)) return false;
        ReplyGuard guard;
        guard.begin(id,esp_timer_get_time()+reply_timeout_us);
        uint32_t reply[4]{};
        if (!receive_gateway_reply(reader,id,limit*2,guard.deadline,reply) ||
            !guard.accepts(reply[1],reply[2],limit*2,esp_timer_get_time())) return false;
        int64_t body_deadline=std::min(guard.deadline,esp_timer_get_time()+reply_body_timeout_us);
        if (!transfer(bytes,reply[2],false,mute,body_deadline) ||
            !guard.accepts(reply[1],reply[2],limit*2,esp_timer_get_time()) ||
            esp_rom_crc32_le(0,bytes,reply[2])!=reply[3]) return false;
        count=reply[2]/2;
        cursor=0;
        if (mute() || cancel_pending()) return false;
        phase=Playing;
        return true;
    }

    void step(const int16_t *input,int n,Mute mute) {
        if (!pcm) return;
        if (phase==Failed) {
            if (esp_timer_get_time()>=until) phase=Local;
            else {
                touch_signals.exchange(0);
                return;
            }
        }
        uint8_t signals=touch_signals.exchange(0);
        auto decision=capture.step(held.load(),signals,mute(),n);
        switch (decision.action) {
        case CaptureAction::Idle:
            return;
        case CaptureAction::Capture:
            count=decision.samples;
            memcpy(pcm+count-n,input,n*2);
            phase=Capture;
            return;
        case CaptureAction::Submit:
            count=decision.samples;
            if (!exchange(mute)) {
                uint8_t late=touch_signals.exchange(0);
                reset(mute() || (late & CaptureCancelSignal) ? Local : Failed);
            } else {
                uint8_t late=touch_signals.exchange(0);
                if (mute() || (late & CaptureCancelSignal)) reset(Local);
            }
            return;
        case CaptureAction::Overflow:
            reset(Failed);
            return;
        case CaptureAction::Discard:
            reset(Local);
            return;
        }
    }
};
}
