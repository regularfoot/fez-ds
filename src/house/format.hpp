#pragma once
#include "room.hpp"

namespace bedroom {
using namespace fez;
using Pixel=uint16_t;
constexpr int Width=256, Height=192, Area=Width*Height;
// Native pixels are shared by 1:1 and hardware 2x. The fitted view is
// separately sampled from geometry to keep half-pixel edges stable.
constexpr int scales[]={24,16};
constexpr int images=sizeof scales/sizeof *scales;
enum ViewMode {Fit,Large,Native,ModeCount};
inline int layer(int mode) {return mode==Fit?0:1;}

// The packer and ARM9 share only fixed-width fields. No pointers on disk.
struct Metadata {
    Header info;
    Projection views[4];
    Door door;
    float maxWidth, minimumY;
    uint32_t celCount;
    Sequence ranges[ClipCount];
    float durations[ClipCount];
    Pixel palette[256];
};
static_assert(sizeof(Metadata)==800+12*ClipCount);
static_assert(sizeof(GomezLibrary::Cel)==16);
inline int screenX(const Room& room,float u,int scale) {
    return int(128.5f+(u-room.across(room.info.focus))*scale);
}
inline int screenY(const Room& room,float y,int scale) {
    return int(96.5f+(room.info.focus.y-y)*scale);
}
}
