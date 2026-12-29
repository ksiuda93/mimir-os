#include "face.hpp"

namespace {
mimir::Face face;
uint16_t frame[mimir::width*mimir::height];
}

extern "C" void touch(unsigned ms,int kind,int x,int y) {
    if (kind == 0) face.input.down(ms,x,y);
    else if (kind == 1) face.input.move(x,y);
    else face.input.up(ms);
}

extern "C" void audio_preview(int value) {
    face.audio=std::clamp(value,mimir::MicFault,mimir::Ack);
}

extern "C" int render(unsigned ms,int present,int mode,unsigned char *rgb) {
    face.update(ms,present,false,mode);
    face.draw(frame);
    int level = face.backlight();
    for (auto p : frame) {
        *rgb++ = (p>>11)*255*level/3100;
        *rgb++ = ((p>>5)&63)*255*level/6300;
        *rgb++ = (p&31)*255*level/3100;
    }
    return level;
}
