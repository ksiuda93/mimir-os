#pragma once
#include <atomic>
#include <cstring>
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace mimir {
enum Phase { Local, Capture, Waiting, Playing, Failed };
inline std::atomic<int> phase{Local};
inline std::atomic<bool> held{false};
struct Talk {
    static constexpr int limit=16000*20;
    int16_t *pcm=nullptr;
    int count=0, cursor=0;
    bool armed=false;
    int64_t until=0;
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
        armed=false;
        phase=next;
        until=esp_timer_get_time()+1500000;
    }
    using Mute=bool(*)();
    bool transfer(void *data,int size,bool send,Mute mute,int64_t deadline) {
        auto p=static_cast<uint8_t*>(data);
        while (size>0) {
            if (mute() || esp_timer_get_time()>deadline) return false;
            int n=send ? usb_serial_jtag_write_bytes(p,std::min(size,512),pdMS_TO_TICKS(20))
                       : usb_serial_jtag_read_bytes(p,std::min(size,512),pdMS_TO_TICKS(20));
            if (n<0) return false;
            size-=n;
            p+=n;
            vTaskDelay(1);
        }
        return !mute();
    }
    bool exchange(Mute mute) {
        phase=Waiting;
        uint8_t discard[128];
        for (int i=0;i<64 && usb_serial_jtag_read_bytes(discard,sizeof discard,0)>0;++i) {}
        uint32_t id=esp_random();
        auto bytes=reinterpret_cast<uint8_t*>(pcm);
        uint32_t header[]={0x3451494d,id,uint32_t(count*2),esp_rom_crc32_le(0,bytes,count*2)};
        auto deadline=esp_timer_get_time()+3000000;
        // Only send PCM after the gateway acknowledges this specific turn.
        uint32_t ack[2]{};
        if (!transfer(header,sizeof header,true,mute,deadline) ||
            !transfer(ack,sizeof ack,false,mute,deadline) || ack[0]!=0x3441494d || ack[1]!=id ||
            !transfer(bytes,count*2,true,mute,esp_timer_get_time()+8000000)) return false;
        uint32_t reply[4]{};
        if (!transfer(reply,sizeof reply,false,mute,esp_timer_get_time()+45000000) ||
            reply[0]!=0x3452494d || reply[1]!=id || !reply[2] || reply[2]>limit*2 || reply[2]%2) return false;
        if (!transfer(bytes,reply[2],false,mute,esp_timer_get_time()+10000000) ||
            esp_rom_crc32_le(0,bytes,reply[2])!=reply[3]) return false;
        count=reply[2]/2;
        cursor=0;
        phase=Playing;
        return true;
    }
    void step(const int16_t *input,int n,Mute mute) {
        if (!pcm) return;
        bool down=held.load();
        if (phase==Failed && esp_timer_get_time()>until) phase=Local;
        if (phase==Local && !down) armed=true;
        if (phase==Local && down && armed) phase=Capture;
        if (phase!=Capture) return;
        if (!down) {
            if (count<4800) reset();
            else if (!exchange(mute)) reset(mute()?Local:Failed);
        } else if (count+n>12*16000) reset(Failed);
        else {
            memcpy(pcm+count,input,n*2);
            count+=n;
        }
    }
};
}
