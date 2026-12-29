#include "face.hpp"
#include <cassert>
#include <array>
using namespace mimir;

int main() {
    Face f;
    auto expect = [&](uint32_t t, bool present, bool touch, Mode want) {
        f.update(t,present,touch);
        assert(f.mode == want);
    };
    expect(0,false,false,Boot);
    expect(700,true,false,Idle);
    expect(120699,false,false,Idle);
    expect(120700,false,false,Sleep);
    expect(120701,true,false,Surprise);
    expect(121400,true,false,Idle);
    expect(241400,false,false,Sleep);
    expect(241401,false,true,Happy);
    expect(243000,false,false,Idle);
    f.last_activity = UINT32_MAX-100;
    expect(500,false,false,Idle);

    std::array<uint16_t,width*height> pixels;
    Face demo;
    for (unsigned t=0;t<33000;t+=33) {
        demo.update(t,true,false,(t/990)%Count);
        demo.draw(pixels.data());
        assert(std::count(pixels.begin(),pixels.end(),0) < width*height);
        for (auto e : demo.eyes) assert(e.x>55 && e.x<width-55);
    }
}
