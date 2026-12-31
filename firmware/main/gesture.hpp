#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mimir {
struct Gesture {
    enum Kind { None, Press, Stroke, Hold, Light };
    Kind kind = None;
    uint32_t started = 0, changed = 0;
    int x0 = 0, y0 = 0, x = 0, initial = 80, brightness = 80;
    Kind released = None;
    bool meter = false;

    void down(uint32_t now, int px, int py) {
        kind = Press;
        started = now;
        x = x0 = px;
        y0 = py;
        initial = brightness;
        meter = false;
        released = None;
    }

    void move(int px, int py) {
        x = px;
        int dx = std::abs(px-x0), dy = std::abs(py-y0);
        // Lock the first clear direction until release, even on a return stroke.
        if (kind == Press) {
            if (dx >= 32 && dx > dy) kind = Stroke;
            else if (dy >= 32 && dy > dx) kind = Light;
        }
        if (kind == Light) {
            brightness = std::clamp(initial+(y0-py)/2, 15, 100);
            meter = true;
        }
    }

    void up(uint32_t now) {
        if (kind == None) return;
        released = kind;
        if (kind == Light) changed = now;
        kind = None;
    }

    void cancel() {
        kind = released = None;
        meter = false;
    }

    void tick(uint32_t now) {
        if (kind == Press && now-started >= 700) kind = Hold;
        if (kind != Light && now-changed >= 900) meter = false;
    }
};
}
