#pragma once
namespace village {
// Keep the old Z0..Z4 wire format on both SD and Slot-1. Decode once on
// read. The middle of the old slider defaults to the wider view.
constexpr unsigned LastZoom=1,UnsetZoom=LastZoom+1;
constexpr unsigned zoomCode(unsigned level){
    return level<=LastZoom?'Z'|((level?'4':'0')<<8):0;
}
constexpr unsigned zoomLevel(unsigned code){
    unsigned old=(code>>8)-'0';
    return (code&255)=='Z'&&old<=4 ? (old>2?LastZoom:0) : UnsetZoom;
}
// BG affine registers store source pixels per screen pixel.
constexpr unsigned zoomStep(unsigned level,unsigned wide=256){
    return level==LastZoom?128:wide;
}
constexpr unsigned zoomMove(unsigned level,int delta){
    return delta<0?0:delta>0?LastZoom:level;
}
}
