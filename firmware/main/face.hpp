#pragma once
#include <algorithm>
#include <cmath>
#include "gesture.hpp"
#include "voice.hpp"

namespace mimir {
constexpr int width = 320, height = 240;
enum Mode { Boot, Idle, Listen, Think, Speak, Happy, Surprise, Alert, Sleep, Offline, Error, Purr, Wink, Yawn, Curious, Count };

struct Face {
    uint32_t last_activity = 0, since = 0, blink = 2000, gaze = 0, seed = 7;
    Gesture input;
    int audio = MicStarting;
    Mode mode = Boot;
    uint32_t mood = 18000;
    bool second = false;
    int targetY = 0;
    int backlight() const { return mode == Sleep ? 8 : input.brightness; }
    float dx = 0, dy = 0, target = 0;
    struct Eye { float x, y, w, h, curve, tilt; };
    Eye eyes[2] = {{96,120,56,4,0,0},{224,120,56,4,0,0}};

    uint32_t random() { return seed = seed * 1664525u + 1013904223u; }

    void update(uint32_t now, bool presence, bool tap, int preview = -1) {
        input.tick(now);
        auto released = input.released;
        input.released = Gesture::None;
        tap = tap || released == Gesture::Press;
        bool active = input.kind != Gesture::None;
        if (audio>0 || presence || active || tap || released != Gesture::None) last_activity = now;
        uint32_t quiet = now - last_activity;
        Mode next = Idle;
        if (preview >= 0 && preview < Count) next = static_cast<Mode>(preview);
        else if (input.kind == Gesture::Stroke || released == Gesture::Stroke) next = Purr;
        else if (input.kind == Gesture::Hold) next = Wink;
        else if (active) next = Listen;
        else if (tap) next = Happy;
        else if (audio==Ack) next = Happy;
        else if (audio>0) next = Listen;
        else if (quiet >= 120000) next = Sleep;
        else if (quiet >= 117600) next = Yawn;
        else if (mode == Sleep || mode == Yawn) next = Surprise;
        else if (mode == Boot && now-since < 650) next = Boot;
        else if (mode == Happy && now-since < 1350) next = Happy;
        else if (mode == Surprise && now-since < 650) next = Surprise;
        else if (mode == Purr && now-since < 1000) next = Purr;
        else if (mode == Wink && now-since < 850) next = Wink;
        else if (mode == Curious && now-since < 1800) next = Curious;
        else if (presence && mode == Idle && int32_t(now-mood) >= 0) {
            constexpr Mode reactions[] = {Curious, Wink, Happy};
            next = reactions[random()%3];
            mood = now + 24000 + random()%26000;
        }
        if (mode != next || tap) {
            mode = next;
            since = now;
            if (mode == Idle) blink = now + 1100 + random()%2200;
        }

        if (int32_t(now - gaze) >= 0) {
            gaze = now + 1100 + random()%3100;
            target = int(random()%65)-32;
            targetY = int(random()%31)-15;
        }
        dx += (target-dx)*.21f;
        dy += (targetY-dy)*.16f;
        int32_t phase = int32_t(now - blink);
        if (phase >= 198) {
            second = !second && (random() >> 30) == 0;
            blink = second ? now+95 : now+2100+random()%3600;
        }
        float t = (now-since)*.001f;
        for (int i=0; i<2; ++i) {
            float s = i ? 1.f : -1.f;
            Eye e{160+64*s,120,54,102,0,0};
            switch (mode) {
            case Boot: e.h = 4+98*std::min(1.f,t*2); break;
            case Idle:
                e.x += dx; e.y += dy+s*7+3*std::sin(t*2);
                if (phase>=0 && phase<198)
                    e.h = 6+96*std::min(1.f,std::max(0.f,(std::abs(phase-99)-42)/57.f));
                break;
            case Curious:
                e.x += 22; e.y -= 12+s*9; e.h += s*30; e.tilt = -7;
                break;
            case Wink:
                if (!i) e = {e.x,122,84,17,14,0};
                else e.y -= 8;
                break;
            case Purr:
                e = {e.x+std::clamp((input.x-160)*.15f,-22.f,22.f),
                     110+6*std::sin(t*11+s*.5f),95,24,39,0};
                break;
            case Yawn: {
                float progress = std::min(t/2.4f,1.f);
                e.h = 10+92*(1-progress)+38*std::sin(progress*3.14159f);
                e.w += 20*progress;
                e.y += 53*progress*progress-14*std::sin(progress*3.14159f);
                break;
            }
            case Listen:
                e.h = audio>0 && audio<=100 ? 122+.64f*audio : 144+5*std::sin(t*6);
                e.w = 62;
                break;
            case Think: e.x += 32; e.y = 78+9*s*std::sin(t*4); e.h = i?84:34; break;
            case Speak: e.h = 94+s*54*std::sin(t*12); e.y = 182-e.h/2; break;
            case Happy: e = {e.x,108+5*std::sin(t*9),94,22,32,0}; break;
            case Surprise: e.w = e.h = 90; break;
            case Alert: e = {e.x,120,82,52,0,-s*18}; break;
            case Sleep: e = {e.x,174+3*std::sin(t*2),74,9,0,0}; break;
            case Offline: e = {e.x,137,72,25,0,s*15}; break;
            default: break;
            }
            auto &a = eyes[i];
            auto ease = [](float &v,float goal){ v += (goal-v)*.36f; };
            ease(a.x,e.x); ease(a.y,e.y); ease(a.w,e.w); a.h += (e.h-a.h)*(mode==Idle && phase>=0 && phase<198 ? .8f : .36f);
            ease(a.curve,e.curve); ease(a.tilt,e.tilt);
        }
    }

    // RGB565, one tightly packed 320 x 240 canvas. No frame allocations.
    void draw(uint16_t *pixels) const {
        std::fill_n(pixels,width*height,0);
        for (auto e : eyes) {
            for (int x=std::max(0,int(e.x)-55); x<=std::min(width-1,int(e.x)+55); ++x) {
                float u = x-e.x, k = u/(e.w*.5f);
                if (mode == Error) {
                    if (std::abs(u)<37)
                        for (int y=74;y<=166;++y)
                            if (std::abs(std::abs(y-120)-std::abs(u))<9)
                                pixels[y*width+x] = 0xf986;
                    continue;
                }
                float r = std::min(e.w,e.h)*.5f;
                float d = std::max(0.f,std::abs(u)-e.w*.5f+r);
                if (d>r) continue;
                float half = e.h*.5f-r+std::sqrt(std::max(0.f,r*r-d*d));
                float mid = e.y + e.curve*k*k + e.tilt*k;
                for (int y=std::max(0,int(mid-half)); y<std::min(height,int(mid+half)); ++y)
                    pixels[y*width+x] = mode==Sleep ? 0x03ef : 0x07fe;
            }
        }
        // Amber dot: active mic. Red slash: muted. Red X: audio fault.
        if (audio!=MicStarting) {
            for (int y=-6;y<=6;++y) for (int x=-6;x<=6;++x) {
                auto &pixel=pixels[(16+y)*width+300+x];
                if (audio>=0 && x*x+y*y <= (audio>0 ? 36 : 16)) pixel=0xfd60;
                if (audio<0 && (std::abs(x+y)<2 || (audio==MicFault && std::abs(x-y)<2)))
                    pixel=0xf986;
            }
        }
        if (input.meter) {
            for (int y=217;y<223;++y)
                for (int x=60;x<260;++x)
                    pixels[y*width+x] = x-60 < input.brightness*2 ? 0x07fe : 0x01a6;
        }
    }
};
}
