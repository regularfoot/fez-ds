#pragma once
#include "layout.hpp"
namespace village::arc {
// Original viewpoints remain in the resident pack. Extra views live in
// independent sector-aligned records, including the moving scenery.
constexpr int Bands=8,Stride=24,Span=Stride+24;
constexpr unsigned Count=2*Angles*Bands+Homes*Poses;
constexpr unsigned Signature=0x32435241; // ARC2
constexpr unsigned Header=2048,Page=144*1024;
constexpr int Slot=1; // non-cardinal, with the same depth format as a normal turn
struct Directory {
    unsigned signature;
    uint8_t outer[27],inner[27],crossing[40];
    uint16_t sector[Count+1];
    unsigned char padding[Header-98-2*(Count+1)];
};
static_assert(sizeof(Directory)==Header);
inline unsigned sectors(unsigned bytes){return (bytes+511)&~511u;}
// A missed VBlank need not lose a whole angle. Spend the spare samples
// at the eased end of the move catching up, without changing simulation
// or holding the final side beyond the original 27 or 40 ticks.
struct Phase {
    int tick=-1,side=-1,direction=0,shown=0;
    int sample(const Directory& d,bool outdoor,int from,int sign,int now){
        int steps=outdoor?Steps:InsideSteps;
        int target=sign==2?d.crossing[now]:outdoor?d.outer[now]:d.inner[now];
        int stop=sign==2?40:27;
        if(side!=from||direction!=sign||tick<0||now<tick)shown=0;
        side=from;direction=sign;tick=now;
        if(target>shown+1&&stop-now>(target-shown)*2)++shown;
        else shown=target;
        int delta=sign<0?-shown:shown;
        return (side*2*steps+delta+8*steps)%(8*steps);
    }
};
inline int bandFor(int top){
    // The final band starts at row 168. Switching at H-192
    // would skip the first 96 pixels of the bottom viewport.
    return top<=0?0:top>=(Bands-1)*Stride*8?Bands-1:top/(Stride*8);
}
inline unsigned pageNumber(bool outside,bool tower,int visit,unsigned position,int band){
    return (outside?((tower?Bands:0)+band)*Angles:2*Angles*Bands+visit*Poses)+position/2;
}
// Only the few dozen rows intersecting the viewport are required. The
// record can be read directly after a Pack header and bound in place.
struct Slice {
    Axis axis;
    unsigned tiles,index,colors,rough;
    Change doors[Homes],lid,gate;
    View lift[4],interior;
    Strip strips[Span];
    void bind(Pack& dst,int band) const {
        dst.axis[Slot]=axis;
        dst.tiles=tiles;dst.index=index;dst.colors=colors;dst.rough=rough;
        dst.rooms[0].views[Slot]=interior;
        dst.gateOpen[Slot]=gate;
        dst.lidOpen[Slot]=dst.lidOpen[Angles+Slot]=lid;
        for(int i=0;i<4;i++)dst.lifts[i][Slot]=lift[i];
        for(int i=0;i<Homes;i++)dst.doorsOpen[Slot][i]=doors[i];
        memset(dst.strips[Slot],0,sizeof dst.strips[Slot]);
        for(int j=0;j<Span&&j+band*Stride<Rows;j++)
            dst.strips[Slot][j+band*Stride]=strips[j];
    }
};
static_assert(sizeof(Slice)%4==0&&sizeof(Pack)%4==0);
inline unsigned bytes(const Directory& d,unsigned i){return (d.sector[i+1]-d.sector[i])*512u;}

}
