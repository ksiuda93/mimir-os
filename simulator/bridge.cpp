#include "face.hpp"

extern "C" void render(unsigned ms,int present,int tap,int mode,unsigned char *rgb) {
    static mimir::Face face;
    static uint16_t frame[mimir::width*mimir::height];
    face.update(ms,present,tap,mode);
    face.draw(frame);
    for (auto p : frame) {
        *rgb++ = (p>>11)*255/31;
        *rgb++ = ((p>>5)&63)*255/63;
        *rgb++ = (p&31)*255/31;
    }
}
