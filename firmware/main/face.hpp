#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mimir {
constexpr int width = 320, height = 240;
enum Mode { Boot, Idle, Listen, Think, Speak, Happy, Surprise, Alert, Sleep, Offline, Error, Count };

struct Face {
    uint32_t last_activity = 0, since = 0, blink = 2000, gaze = 0, seed = 7;
    Mode mode = Boot;
    float dx = 0, dy = 0, target = 0;
    struct Eye { float x, y, w, h, curve, tilt; };
    Eye eyes[2] = {{96,120,56,4,0,0},{224,120,56,4,0,0}};

    uint32_t random() { return seed = seed * 1664525u + 1013904223u; }

    void update(uint32_t now, bool presence, bool tap, int preview = -1) {
        if (presence || tap) last_activity = now;
        Mode next = mode;
        if (preview >= 0 && preview < Count) next = static_cast<Mode>(preview);
        else if (tap) next = Happy;
        else if (now - last_activity >= 120000) next = Sleep;
        else if (mode == Sleep) next = Surprise;
        else if (mode == Boot && now - since < 650) next = Boot;
        else if (mode == Happy && now - since < 1350) next = Happy;
        else if (mode == Surprise && now - since < 650) next = Surprise;
        else next = Idle;
        if (mode != next || tap) { mode = next; since = now; }

        if (int32_t(now - gaze) >= 0) {
            gaze = now + 1300 + random()%2700;
            target = int(random()%65)-32;
        }
        dx += (target-dx)*.16f;
        dy = 4*std::sin(now*.0025f);
        int32_t phase = int32_t(now - blink);
        if (phase > 160) blink = now + 2000 + random()%4000;
        float t = (now-since)*.001f;
        for (int i=0; i<2; ++i) {
            float s = i ? 1.f : -1.f;
            Eye e{160+64*s,120,54,102,0,0};
            switch (mode) {
            case Boot: e.h = 4+98*std::min(1.f,t*2); break;
            case Idle:
                e.x += dx; e.y += dy+s*7;
                if (phase>=0 && phase<160) e.h = 5+std::abs(phase-80)*1.2f;
                break;
            case Listen: e.h = 144+5*std::sin(t*6); e.w = 62; break;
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
            ease(a.x,e.x); ease(a.y,e.y); ease(a.w,e.w); ease(a.h,e.h);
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
    }
};
}
