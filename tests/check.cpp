#include "face.hpp"
#include <cassert>
#include <array>
using namespace mimir;

void check_audio() {
    VoiceGate gate;
    for (int i=0;i<7;++i) assert(gate.step(true,90)==Ready);
    assert(gate.step(false,0)==Ready);
    for (int i=0;i<8;++i) gate.step(true,12);
    assert(gate.listening);
    int low=gate.level;
    for (int i=0;i<16;++i) gate.step(true,88);
    assert(gate.level>low);
    for (int i=0;i<44;++i) assert(gate.step(false,0)>0);
    assert(gate.step(false,0)==Ack);
    for (int i=0;i<50;++i) gate.step(true,100);
    assert(!gate.listening && !gate.guard);
    for (int i=0;i<10;++i) gate.step(true,50);
    for (int i=0;i<48;++i) assert(gate.step(false,0)!=Ack);
    assert(!gate.listening);

    Chirp sound;
    assert(sound.next()==0);
    sound.pos=0;
    int peak=0;
    for (int i=0;i<Chirp::length;++i) peak=std::max(peak,std::abs(int(sound.next())));
    assert(peak>8000 && peak<=Chirp::amplitude && sound.next()==0);
    assert(Chirp::length==3200);
    sound.pos=0;
    assert(sound.next()==0); // tapered start
    for (int i=1;i<Chirp::length-1;++i) sound.next();
    assert(std::abs(int(sound.next()))<10 && sound.next()==0);

    Face face;
    face.update(121000,false,false);
    assert(face.mode==Sleep);
    face.audio=10;
    for (int i=0;i<10;++i) face.update(121100+33*i,false,false);
    assert(face.mode==Listen);
    float h=face.eyes[0].h;
    face.audio=90;
    face.update(121500,false,false);
    assert(face.eyes[0].h>h);
    face.audio=Ack;
    face.update(121600,false,false);
    assert(face.mode==Happy);
    std::array<uint16_t,width*height> pixels;
    face.audio=MicMuted;
    face.draw(pixels.data());
    assert(pixels[16*width+300]==0xf986 && pixels[19*width+303]==0);
    face.audio=MicFault;
    face.draw(pixels.data());
    assert(pixels[19*width+303]==0xf986);
}

int main() {
    check_audio();
    Face f;
    auto expect = [&](uint32_t t, bool present, bool touch, Mode want) {
        f.update(t,present,touch);
        assert(f.mode == want);
    };
    expect(0,false,false,Boot);
    expect(700,true,false,Idle);
    expect(118299,false,false,Idle);
    expect(118300,false,false,Yawn);
    expect(120699,false,false,Yawn);
    expect(120700,false,false,Sleep);
    expect(120701,true,false,Surprise);
    expect(121400,true,false,Idle);
    expect(241400,false,false,Sleep);
    expect(241401,false,true,Happy);
    expect(243000,false,false,Idle);
    f.last_activity = UINT32_MAX-100;
    expect(500,false,false,Idle);

    Face g;
    auto step = [&](uint32_t t, Mode want) {
        g.update(t,false,false);
        assert(g.mode == want);
    };
    g.input.down(1000,160,100);
    g.input.up(1050);
    step(1060,Happy);
    g.input.down(2000,160,100);
    step(2699,Listen);
    step(2700,Wink);
    g.input.up(2710);
    step(2720,Wink);
    g.input.down(3000,70,100);
    g.input.move(140,106);
    step(3060,Purr);
    g.input.move(40,200);
    step(3900,Purr);
    g.input.up(3910);
    assert(g.backlight()==80);
    g.input.down(4200,160,80);
    g.input.move(160,230);
    step(4300,Listen);
    assert(g.backlight()==15 && g.input.meter);
    g.input.move(160,0);
    assert(g.backlight()==100);
    g.input.up(4400);
    step(4400,Idle);
    step(5300,Idle);
    assert(!g.input.meter);
    step(124400,Sleep);
    assert(g.backlight()==8);
    g.update(124450,true,false);
    assert(g.mode==Surprise && g.backlight()==100);
    g.input.down(UINT32_MAX-400,160,100);
    step(300,Wink);

    // A fast gesture may complete between two display ticks while asleep.
    Face quick;
    quick.update(120001,false,false);
    quick.input.down(120002,160,80);
    quick.input.move(160,180);
    quick.input.up(120010);
    quick.update(120033,false,false);
    assert(quick.backlight()==30 && quick.mode==Surprise);
    quick.input.down(120040,10,110);
    quick.input.move(140,110);
    quick.input.up(120045);
    quick.update(120066,false,false);
    assert(quick.mode==Purr);

    Face awake;
    bool blinkPair=false, emotion=false;
    for (unsigned t=0;t<180000;t+=33) {
        awake.update(t,true,false);
        blinkPair |= awake.second;
        emotion |= awake.mode==Curious || awake.mode==Wink || awake.mode==Happy;
        assert(awake.mode!=Sleep && awake.mode!=Yawn);
    }
    assert(emotion && blinkPair);

    std::array<uint16_t,width*height> pixels;
    Face demo;
    for (unsigned t=0;t<33000;t+=33) {
        demo.update(t,true,false,(t/990)%Count);
        demo.draw(pixels.data());
        assert(std::count(pixels.begin(),pixels.end(),0) < width*height);
        for (auto e : demo.eyes) assert(e.x>55 && e.x<width-55);
    }
}
