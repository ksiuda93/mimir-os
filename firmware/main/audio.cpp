#include "voice.hpp"
#include <atomic>
#include "bsp/esp-box-3.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "talk.hpp"
#include "esp_aec.h"
#include "esp_ns.h"
#include "esp_vad.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace mimir {
namespace {
constexpr int rate=16000, frame=160, capacity=1024, volume=65;
constexpr const char *tag="voice";
std::atomic<int> state{MicStarting};
bool muted() { return gpio_get_level(BSP_MUTE_STATUS)==0; }

bool check(const char *operation, int result) {
    if (result==0) return true;
    ESP_LOGE(tag,"%s failed: %d",operation,result);
    return false;
}

struct Pipeline {
    esp_codec_dev_handle_t mic=nullptr, speaker=nullptr;
    aec_handle_t *aec=nullptr;
    ns_handle_t ns=nullptr;
    vad_handle_t vad=nullptr;
    bool pa_configured=false, speaker_open=false, mic_open=false;
    int samples=0, used=0;
    int16_t stereo[2*capacity]{}, mono[capacity]{}, reference[capacity]{}, clean[capacity]{};
    int16_t input[frame]{}, filtered[frame]{};
    Talk talk;
    VoiceGate gate;
    Chirp chirp;
    const char *tone=nullptr;
    int tone_samples=0, tone_peak=0;

    // The BOX-3 BSP defines GPIO46 as an active-high amplifier enable.
    // Enable input readback as well as output, so the log reports the pin level.
    bool pa(bool enabled) {
        if (!pa_configured) {
            if (!check("PA GPIO direction",gpio_set_direction(BSP_POWER_AMP_IO,GPIO_MODE_INPUT_OUTPUT)))
                return false;
            pa_configured=true;
        }
        if (!check("PA GPIO level",gpio_set_level(BSP_POWER_AMP_IO,enabled))) return false;
        int actual=gpio_get_level(BSP_POWER_AMP_IO);
        ESP_LOGI(tag,"PA GPIO%d requested=%d readback=%d",int(BSP_POWER_AMP_IO),int(enabled),actual);
        return actual==int(enabled);
    }

    void codec_status() {
        int mute_reg=-1, volume_reg=-1, actual_volume=-1;
        bool output_muted=false;
        int m=esp_codec_dev_read_reg(speaker,0x31,&mute_reg);
        int v=esp_codec_dev_read_reg(speaker,0x32,&volume_reg);
        int mv=esp_codec_dev_get_out_mute(speaker,&output_muted);
        int vv=esp_codec_dev_get_out_vol(speaker,&actual_volume);
        ESP_LOGI(tag,"ES8311 DAC reg31=0x%x (rc=%d), reg32=0x%x (rc=%d), mute=%d (rc=%d), volume=%d (rc=%d)",
                 unsigned(mute_reg),m,unsigned(volume_reg),v,int(output_muted),mv,actual_volume,vv);
    }

    bool output(bool enabled) {
        if (!enabled) {
            bool p=pa(false);
            bool m=check("ES8311 mute",esp_codec_dev_set_out_mute(speaker,true));
            return p && m;
        }
        if (!check("ES8311 volume",esp_codec_dev_set_out_vol(speaker,volume)) ||
            !check("ES8311 unmute",esp_codec_dev_set_out_mute(speaker,false)) ||
            !pa(true)) return false;
        codec_status();
        return true;
    }

    bool init() {
        gpio_config_t cfg{};
        cfg.pin_bit_mask=1ULL<<BSP_MUTE_STATUS;
        cfg.mode=GPIO_MODE_INPUT;
        cfg.pull_up_en=GPIO_PULLUP_ENABLE;
        if (!check("Mute GPIO config",gpio_config(&cfg))) return false;
        speaker=bsp_audio_codec_speaker_init();
        mic=bsp_audio_codec_microphone_init();
        if (!speaker || !mic) {
            ESP_LOGE(tag,"Codec init: ES8311=%d ES7210=%d",speaker!=nullptr,mic!=nullptr);
            return false;
        }
        esp_codec_dev_sample_info_t fmt{};
        fmt.sample_rate=rate;
        fmt.bits_per_sample=16;
        fmt.channel=2;
        if (!check("ES8311 open",esp_codec_dev_open(speaker,&fmt))) return false;
        speaker_open=true;
        // Keep the amp off until both sides of the shared I2S bus are configured.
        if (!output(false)) return false;
        if (!check("ES7210 open",esp_codec_dev_open(mic,&fmt))) return false;
        mic_open=true;
        if (!check("ES7210 input gain",esp_codec_dev_set_in_gain(mic,30))) return false;
        ESP_LOGI(tag,"I2S duplex 16000 Hz / stereo / 16 bit; TX GPIO%d",int(BSP_I2S_DOUT));
        aec=aec_create(rate,8,1,AEC_MODE_SR_LOW_COST);
        ns=ns_create(10);
        vad=vad_create(VAD_MODE_2);
        if (!aec || !ns || !vad) {
            ESP_LOGE(tag,"DSP init: AEC=%d NS=%d VAD=%d",aec!=nullptr,ns!=nullptr,vad!=nullptr);
            return false;
        }
        samples=aec_get_chunksize(aec);
        return samples>0 && samples<=capacity;
    }

    void start_tone(const char *reason) {
        chirp.pos=0;
        tone=reason;
        tone_samples=tone_peak=0;
        ESP_LOGI(tag,"I2S TX %s tone scheduled (%d samples)",reason,Chirp::length);
    }

    void detect() {
        ns_process(ns,input,filtered);
        float energy=0;
        for (auto v:filtered) energy+=float(v)*v;
        float rms=std::sqrt(energy/frame);
        bool speech=vad_process(vad,filtered,rate,10)==VAD_SPEECH && rms>65;
        int previous=gate.guard, active=gate.active;
        bool listening=gate.listening;
        int current=gate.step(speech,int(100*rms/(900+rms)));
        if (!listening && gate.listening) ESP_LOGI(tag,"VAD speech started");
        if (listening && !gate.listening)
            ESP_LOGI(tag,"VAD speech ended: %d positive frames, ack=%d",active,int(current==Ack));
        if (current==Ack && !previous) start_tone("VAD ack");
        state.store(current);
    }

    bool run() {
        talk.init();
        bool paused=muted();
        int warmup=rate/3;
        if (paused) {
            if (!check("ES7210 mute",esp_codec_dev_set_in_mute(mic,true))) return false;
            ESP_LOGI(tag,"Boot speaker test skipped: physical mute");
        } else {
            if (!output(true)) return false;
            // Independent of VAD, but using the same full-duplex PCM path.
            if (!muted()) {
                start_tone("boot self-test");
                warmup=rate; // suppress VAD throughout playback and settling
            }
        }
        for (;;) {
            if (talk.cancel_pending()) talk.cancel();
            if (muted()) {
                if (phase!=Local || talk.pending()) talk.reset();
                state.store(MicMuted);
                gate={};
                chirp={};
                tone=nullptr;
                used=0;
                if (!paused) {
                    if (!output(false) ||
                        !check("ES7210 mute",esp_codec_dev_set_in_mute(mic,true))) return false;
                    paused=true;
                }
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            if (paused) {
                if (!check("ES7210 unmute",esp_codec_dev_set_in_mute(mic,false)) ||
                    !output(true)) return false;
                paused=false;
                warmup=rate/3;
                state.store(MicStarting);
            }
            int bytes=samples*2*sizeof(int16_t);
            if (!check("I2S RX read",esp_codec_dev_read(mic,stereo,bytes))) return false;
            if (muted()) continue;
            bool playing=phase==Playing;
            for (int i=0;i<samples;++i) {
                mono[i]=(int(stereo[2*i])+stereo[2*i+1])/2;
                if (tone && chirp.pos<Chirp::length) ++tone_samples;
                reference[i]=playing ? (talk.cursor<talk.count ? talk.pcm[talk.cursor++]/2 : 0) : chirp.next();
                if (tone) tone_peak=std::max(tone_peak,std::abs(int(reference[i])));
                stereo[2*i]=stereo[2*i+1]=reference[i];
            }
            if (muted()) continue;
            if (!check("I2S TX write",esp_codec_dev_write(speaker,stereo,bytes))) return false;
            if (tone && chirp.pos>=Chirp::length) {
                ESP_LOGI(tag,"I2S TX %s complete: submitted=%d samples/channel, PCM peak=%d; acoustic output unverified",
                         tone,tone_samples,tone_peak);
                tone=nullptr;
            }
            aec_process(aec,mono,reference,clean);
            if (playing && talk.cursor==talk.count) {
                talk.reset();
                warmup=rate/2;
            }
            if (!playing && warmup<=0 && !tone) talk.step(mono,samples,muted);
            if (playing || phase!=Local) {
                gate={};
                used=0;
                state.store(Ready);
            } else if (warmup>0) {
                warmup-=samples;
            } else {
                for (int i=0;i<samples;++i) {
                    input[used++]=clean[i];
                    if (used==frame) { used=0; detect(); }
                }
            }
            // RX/TX may return immediately when their DMA queues are ready.
            // Yield a full tick even when catching up; IDLE1 must run.
            vTaskDelay(1);
        }
    }

    void close() {
        if (speaker_open) {
            output(false);
            esp_codec_dev_close(speaker);
        }
        if (mic_open) esp_codec_dev_close(mic);
        if (aec) aec_destroy(aec);
        if (ns) ns_destroy(ns);
        if (vad) vad_destroy(vad);
    }
};

void worker(void *) {
    static Pipeline pipe;
    if (pipe.init()) {
        ESP_LOGI(tag,"Local speech detection ready, AEC block %d",pipe.samples);
        pipe.run();
    }
    state.store(MicFault);
    ESP_LOGE(tag,"Audio unavailable, continuing with touch and radar");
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
