#include "voice.hpp"
#include <atomic>
#include "bsp/esp-box-3.h"
#include "esp_log.h"
#include "esp_aec.h"
#include "esp_ns.h"
#include "esp_vad.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace mimir {
namespace {
constexpr int rate=16000, frame=160, capacity=1024;
std::atomic<int> state{MicStarting};
bool muted() { return gpio_get_level(BSP_MUTE_STATUS)==0; }

struct Pipeline {
    esp_codec_dev_handle_t mic=nullptr, speaker=nullptr;
    aec_handle_t *aec=nullptr;
    ns_handle_t ns=nullptr;
    vad_handle_t vad=nullptr;
    int samples=0, used=0;
    int16_t stereo[2*capacity]{}, mono[capacity]{}, reference[capacity]{}, clean[capacity]{};
    int16_t input[frame]{}, filtered[frame]{};
    VoiceGate gate;
    Chirp chirp;

    bool init() {
        gpio_config_t cfg{};
        cfg.pin_bit_mask=1ULL<<BSP_MUTE_STATUS;
        cfg.mode=GPIO_MODE_INPUT;
        cfg.pull_up_en=GPIO_PULLUP_ENABLE;
        if (gpio_config(&cfg)!=ESP_OK) return false;
        speaker=bsp_audio_codec_speaker_init();
        mic=bsp_audio_codec_microphone_init();
        esp_codec_dev_sample_info_t fmt{};
        fmt.sample_rate=rate;
        fmt.bits_per_sample=16;
        fmt.channel=2;
        if (!mic || !speaker || esp_codec_dev_open(speaker,&fmt)!=0 ||
            esp_codec_dev_open(mic,&fmt)!=0 || esp_codec_dev_set_in_gain(mic,30)!=0 ||
            esp_codec_dev_set_out_vol(speaker,48)!=0) return false;
        aec=aec_create(rate,8,1,AEC_MODE_SR_LOW_COST);
        ns=ns_create(10);
        vad=vad_create(VAD_MODE_2);
        if (!aec || !ns || !vad) return false;
        samples=aec_get_chunksize(aec);
        return samples>0 && samples<=capacity;
    }

    void detect() {
        ns_process(ns,input,filtered);
        float energy=0;
        for (auto v:filtered) energy+=float(v)*v;
        float rms=std::sqrt(energy/frame);
        bool speech=vad_process(vad,filtered,rate,10)==VAD_SPEECH && rms>65;
        int previous=gate.guard;
        int current=gate.step(speech,int(100*rms/(900+rms)));
        if (current==Ack && !previous) chirp.pos=0;
        state.store(current);
    }

    bool run() {
        bool paused=false;
        int warmup=rate/3;
        for (;;) {
            if (muted()) {
                state.store(MicMuted);
                gate={};
                chirp={};
                used=0;
                if (!paused) {
                    esp_codec_dev_set_out_mute(speaker,true);
                    esp_codec_dev_set_in_mute(mic,true);
                    paused=true;
                }
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            if (paused) {
                esp_codec_dev_set_in_mute(mic,false);
                esp_codec_dev_set_out_mute(speaker,false);
                paused=false;
                warmup=rate/3; // discard stale DMA blocks after unmuting
                state.store(MicStarting);
            }
            int bytes=samples*2*sizeof(int16_t);
            if (esp_codec_dev_read(mic,stereo,bytes)!=0) return false;
            if (muted()) continue;
            for (int i=0;i<samples;++i) {
                mono[i]=(int(stereo[2*i])+stereo[2*i+1])/2;
                reference[i]=chirp.next();
                stereo[2*i]=stereo[2*i+1]=reference[i];
            }
            if (esp_codec_dev_write(speaker,stereo,bytes)!=0) return false;
            aec_process(aec,mono,reference,clean);
            if (warmup>0) { warmup-=samples; continue; }
            for (int i=0;i<samples;++i) {
                input[used++]=clean[i];
                if (used==frame) { used=0; detect(); }
            }
        }
    }

    void close() {
        if (speaker) esp_codec_dev_close(speaker);
        if (mic) esp_codec_dev_close(mic);
        if (aec) aec_destroy(aec);
        if (ns) ns_destroy(ns);
        if (vad) vad_destroy(vad);
    }
};

void worker(void *) {
    static Pipeline pipe;
    if (pipe.init()) {
        ESP_LOGI("voice","Local speech detection ready, AEC block %d",pipe.samples);
        pipe.run();
    }
    state.store(MicFault);
    ESP_LOGE("voice","Audio unavailable, continuing with touch and radar");
    pipe.close();
    vTaskDelete(nullptr);
}
}
int microphone() { return state.load(); }
void start_audio() {
    if (xTaskCreatePinnedToCore(worker,"voice",12288,nullptr,5,nullptr,1)!=pdPASS)
        state.store(MicFault);
}
}
