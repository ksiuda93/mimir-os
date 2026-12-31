#include "face.hpp"
#include "talk_state.hpp"
#include <cassert>
#include <array>
#include <cstring>
#include <vector>
using namespace mimir;

struct ByteStream {
    const std::vector<uint8_t> &data;
    size_t pos=0;
    bool operator()(void *out,size_t size,int64_t) {
        if (size>data.size()-pos) return false;
        std::memcpy(out,data.data()+pos,size);
        pos+=size;
        return true;
    }
};

void append_u32(std::vector<uint8_t> &data,uint32_t value) {
    for (int i=0;i<4;++i) data.push_back(uint8_t(value>>(i*8)));
}

void append_ack(std::vector<uint8_t> &data,uint32_t id) {
    append_u32(data,GatewayAckMagic);
    append_u32(data,id);
}

void append_reply(std::vector<uint8_t> &data,uint32_t id,const std::vector<uint8_t> &pcm) {
    append_u32(data,GatewayReplyMagic);
    append_u32(data,id);
    append_u32(data,uint32_t(pcm.size()));
    append_u32(data,0);
    data.insert(data.end(),pcm.begin(),pcm.end());
}

void check_talk_state() {
    Gesture lost;
    lost.down(1000,280,200);
    lost.tick(1700);
    assert(lost.kind==Gesture::Hold);
    lost.cancel();
    assert(lost.kind==Gesture::None && lost.released==Gesture::None);

    CaptureSession capture;
    auto result=capture.step(false,0,false,160);
    assert(result.action==CaptureAction::Idle && capture.armed);
    result=capture.step(true,0,false,160);
    assert(result.action==CaptureAction::Capture && result.samples==160);
    result=capture.step(false,CaptureCancelSignal,false,160);
    assert(result.action==CaptureAction::Discard && !capture.pending());
    result=capture.step(true,0,false,160);
    assert(result.action==CaptureAction::Idle);
    capture.step(false,0,false,160);
    result=capture.step(true,0,false,160);
    assert(result.action==CaptureAction::Capture);
    result=capture.step(false,0,false,160);
    assert(result.action==CaptureAction::Discard);
    capture.step(false,0,false,160);
    result=capture.step(true,0,false,160);
    assert(result.action==CaptureAction::Capture);
    result=capture.step(true,0,true,160);
    assert(result.action==CaptureAction::Discard && !capture.pending());

    capture.step(false,0,false,160);
    for (uint32_t i=0;i<CaptureSession::min_samples/160;++i)
        result=capture.step(true,0,false,160);
    assert(result.action==CaptureAction::Capture);
    result=capture.step(false,CaptureReleaseSignal,false,160);
    assert(result.action==CaptureAction::Submit && result.samples==CaptureSession::min_samples);

    capture.step(false,0,false,160);
    result=capture.step(true,0,false,160);
    assert(result.action==CaptureAction::Capture);
    result=capture.step(false,CaptureReleaseSignal,false,160);
    assert(result.action==CaptureAction::Discard);

    capture.reset();
    capture.step(false,0,false,160);
    for (uint32_t i=0;i<CaptureSession::max_samples/160;++i)
        result=capture.step(true,0,false,160);
    assert(capture.samples==CaptureSession::max_samples);
    result=capture.step(true,0,false,1);
    assert(result.action==CaptureAction::Overflow && !capture.pending());
    result=capture.step(false,CaptureReleaseSignal,false,160);
    assert(result.action==CaptureAction::Idle && capture.armed);
    result=capture.step(true,0,false,160);
    assert(result.action==CaptureAction::Capture);

    ReplyGuard reply;
    reply.begin(42,1000);
    assert(reply.accepts(42,320,640000,999));
    assert(!reply.accepts(43,320,640000,999));
    assert(!reply.accepts(42,321,640000,999));
    assert(reply.expired(1000));
    assert(!reply.accepts(42,320,640000,1000));
    reply.begin(43,2000);
    assert(!reply.accepts(42,320,640000,1500));
    assert(reply.accepts(43,320,640000,1500));

    std::vector<uint8_t> inbound{'l','o','g'};
    append_reply(inbound,42,{1,2,3,4});
    append_ack(inbound,42);
    append_ack(inbound,43);
    ByteStream ack_stream{inbound};
    assert(receive_gateway_ack(ack_stream,43,640000,1000));

    inbound.clear();
    append_reply(inbound,42,{1,2,3,4});
    append_ack(inbound,43);
    append_reply(inbound,43,{5,6});
    ByteStream reply_stream{inbound};
    uint32_t header[4]{};
    assert(receive_gateway_reply(reply_stream,43,640000,1000,header));
    assert(header[0]==GatewayReplyMagic && header[1]==43 && header[2]==2);
    uint8_t pcm[2]{};
    assert(reply_stream(pcm,sizeof pcm,1000));
    assert(pcm[0]==5 && pcm[1]==6);
}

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
    check_talk_state();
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
