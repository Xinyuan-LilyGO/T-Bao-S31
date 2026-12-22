#pragma once
#include <stdint.h>
namespace glass_art {
constexpr int kWidth=256,kHeight=112;
constexpr uint16_t rgb(unsigned r,unsigned g,unsigned b) { return ((r&248)<<8)|((g&252)<<3)|(b>>3); }
struct Canvas {
    uint16_t *pixels;
    constexpr void box(int x,int y,int w,int h,uint16_t color) {
        for(int yy=y; yy<y+h; ++yy) for(int xx=x; xx<x+w; ++xx) {
            if(xx<0 || xx>=128 || yy<0 || yy>=56) continue;
            for(int j=0;j<2;++j) for(int i=0;i<2;++i)
                pixels[(yy*2+j)*kWidth+xx*2+i]=color;
        }
    }
    constexpr void frame(int x,int y,int w,int h,uint16_t color) {
        box(x,y,w,2,color); box(x,y+h-2,w,2,color);
        box(x,y,2,h,color); box(x+w-2,y,2,h,color);
    }
};
constexpr void draw(Canvas &c,int x,int y,uint32_t ms,bool connected,bool spin) {
    const auto black=rgb(36,39,41),edge=rgb(86,91,92),lens=rgb(205,229,230);
    const int squash=spin ? int((ms/100)%6) : 0;
    c.box(x-20,y+23,42,2,rgb(218,204,170));
    c.box(x-19,y-3,5,17,edge); c.box(x+16,y-3,4,15,edge);
    c.frame(x-19+squash,y+3,17-squash,15,black);
    c.frame(x+2,y+3,17-squash,15,black);
    c.box(x-17+squash,y+5,13-squash,11,lens);
    c.box(x+4,y+5,13-squash,11,lens);
    c.box(x-2,y+4,5,3,black);
    c.box(x-25,y-2,11,12,black); c.box(x-23,y,5,5,edge);
    c.box(x-22,y+1,2,2,connected ? rgb(127,216,139) : rgb(232,188,87));
    c.box(x-17,y+7,7,6,rgb(178,211,195));
    c.box(x-15,y+9,3,3,rgb(104,208,142));
    if(ms%3200<2980) {
        c.box(x-11+squash,y+9,2,4,black); c.box(x+8,y+9,2,4,black);
    } else { c.box(x-11+squash,y+11,3,1,black); c.box(x+8,y+11,3,1,black); }
    c.box(x-2,y+19,4,1,rgb(239,159,158));
}
}
