#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mimir {
// A single snapshot crosses from the audio task to the UI. Positive levels
// 1..100 mean speech, zero means detection is active but the room is quiet.
constexpr int MicStarting=-3, MicFault=-2, MicMuted=-1, Ready=0, Ack=101;
int microphone();
void start_audio();

struct VoiceGate {
    int active=0, quiet=0, guard=0, level=0;
    bool listening=false;

    // Each call consumes exactly 10 ms of processed audio.
    int step(bool speech, int strength) {
        if (guard>0) {
            --guard;
            return guard>=35 ? Ack : Ready;
        }
        if (speech) {
            quiet=0;
            active=std::min(active+1,1000);
            if (active>=8) listening=true;
        } else if (!listening) {
            active=0;
        } else if (++quiet>=45) {
            bool confirm=active>=22;
            *this={};
            if (confirm) {
                guard=50;
                return Ack;
            }
        }
        if (!listening) return Ready;
        level=(2*level+(speech?std::clamp(strength,0,100):0))/3;
        return std::max(1,level);
    }
};

// One short, tapered UI chirp. The same samples drive both I2S and AEC.
struct Chirp {
    static constexpr int length=3200, amplitude=10000;
    int pos=length;
    int16_t next() {
        if (pos>=length) return 0;
        float t=float(pos++)/length;
        float envelope=std::sin(3.141593f*t);
        return int16_t(amplitude*envelope*envelope*std::sin(6.283185f*(130*t+28*t*t)));
    }
};
}
