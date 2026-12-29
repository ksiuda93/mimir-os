// Export the actual firmware's 4 x 2 expression sheet as a PPM image.
#include "face.hpp"
#include <cstdio>

int main() {
    using namespace mimir;
    static uint16_t grid[8][width*height];
    Face f;
    for (int i=0;i<8;i++) {
        for (int j=0;j<24;j++) f.update((i*24+j)*33,true,false,i+1);
        f.draw(grid[i]);
    }
    printf("P6\n%d %d\n255\n",width*4,height*2);
    for (int y=0;y<height*2;y++) {
        for (int x=0;x<width*4;x++) {
            auto p = grid[(y/height)*4+x/width][(y%height)*width+x%width];
            putchar((p>>11)*255/31);
            putchar(((p>>5)&63)*255/63);
            putchar((p&31)*255/31);
        }
    }
}
