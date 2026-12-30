#pragma once
#include "catalog.hpp"

namespace campaign {
// The same layer order and nearest texel sampling as portals.bin.
// Entry zero is an empty tile. Preserve the palettes of the small
// 4 x 128 sky strips rather than scaling them to the atlas width.
struct GateSheet {
    enum Image : unsigned {
        NatureSky, WaterfrontC, WaterfrontB, WaterfrontA,
        GraveSky, GraveC, GraveB, GraveA, GraveRain,
        IndustrySky, IndustryB, IndustryF, SewerBricks, Sewage,
        ZuSky, AboveC, AboveB, AboveA, Count
    };
    static constexpr unsigned Magic=0x31534744,Limit=448,Cells=8704;
    struct Layer {
        uint16_t w,h,first,columns;
        unsigned cell(int x,int y)const{
            return first+((unsigned(y)&(h-1))>>4)*columns+((unsigned(x)&(w-1))>>4);
        }
    };
    struct Tile {
        uint32_t colors[32];
        uint8_t sample[256];
        unsigned texel(unsigned x,unsigned y)const{
            return colors[sample[(x&15)+16*(y&15)]];
        }
    };
    uint32_t magic,used;
    Layer layer[Count];
    uint16_t refs[Cells];
    Tile tile[Limit];
    const Tile* get(unsigned cell)const{
        unsigned code=refs[cell];
        return code&&code<=used?tile+code-1:nullptr;
    }
    static const GateSheet* at(const uint8_t* area,unsigned size){
        if(size<bufWidth(sizeof(GateSheet))||
           !(reinterpret_cast<const Local*>(area)->flags&Local::Gates))return nullptr;
        auto p=reinterpret_cast<const GateSheet*>(area+size-bufWidth(sizeof(GateSheet)));
        return p->magic==Magic&&p->used<=Limit?p:nullptr;
    }
};
}
