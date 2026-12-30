#pragma once
#include "room.hpp"
namespace campaign {
using namespace fez;
using Pixel=uint16_t;
constexpr unsigned Views=12,Edge=32,Pixels=Edge*Edge,Reserve=2160*1024;
constexpr unsigned bufWidth(unsigned bytes){return (bytes+511)&~511u;}
// Recess layers are merged at export. Keep the last id for the
// removable rock face in the two waterfall rooms only.
constexpr unsigned ClosedCascade=HeartMesh-1;
struct Stamp {
    int16_t x,y;
    uint16_t object,bytes;
    unsigned offset;
};
struct Tile {
    Pixel colors[Pixels];
    int16_t depth[Pixels/4];
};
struct Sheet { unsigned start,count,bytes; };
// Full-resolution coverage of the fixed wide ELDERS shot. No
// characters, sky, beam, text or effects are in this data. A span
// carries RGB555 and the original signed foreground depths.
struct TempleViews {
    static constexpr unsigned Magic=0x31564c45;
    static constexpr int Scale=546;
    unsigned magic,bytes;
    Sheet stone[Views];
    struct View { int16_t left,top; unsigned begin,end; } side[Views];
    struct Run { uint16_t at,len; };
};
static_assert(sizeof(TempleViews)<=512);
struct RitualAtlas {
    uint8_t beam[2][128];
    struct Star {uint8_t x,y;Pixel color;};
    unsigned count;
    Star stars[1024];
};
struct Graphic {unsigned offset;uint16_t w,h;};
struct Font {
    uint16_t code;
    int8_t left,top;
    uint8_t width,height,advance,reserved;
    unsigned rows[18];
};
// axis bits 0..3 describe the plane and winding. On fixed tiles, bits
// 4..9 and 10..15 can mark the width and height of an opaque rectangle.
struct Face {
    int16_t center[3];
    uint16_t axis,object,texture;
    // The exported flags are consumed during load. In the stationary
    // mesh only, adjacent identical tiles use hardware repeat.
    int plane()const{return axis&3;}
    // A wall within 0.1 units can change sides during a head turn.
    int facing()const{return axis&192;}
    // Loaded faces only. Two bits above the model ID indicate a
    // vertical origin one 128-block band above or below the eye.
    int band()const{return int16_t(object)>>14;}
    unsigned model()const{return object&16383;}
    int height()const{return center[1]+32768*band();}
    int tilesU()const{return 1+((axis>>2)&15);}
    int tilesV()const{return 1+((axis>>8)&15);}
};
struct alignas(4) Pattern {uint8_t indices[128];Pixel palette[16];};
static_assert(sizeof(Pattern)==160);
// The idle 256x192 depth buffer holds texture references, the sky,
// then either 16K extra face links or 1552 spatial index pages.
// Collections above 11,568 materials can use the full page area when
// there are at most 49,152 faces.
constexpr unsigned SkyReserve=42400,DepthWords=256*192;
constexpr unsigned LinkStart=DepthWords-16384,PageStart=DepthWords-1552*8;
constexpr unsigned LensPatterns=PageStart-SkyReserve/sizeof(uint16_t);
constexpr bool lensFits(unsigned faces,unsigned patterns){
    return faces<65535 && patterns<=(faces>DepthWords?LinkStart:PageStart)-SkyReserve/sizeof(uint16_t);
}
// Item meshes are local to the glasses. They must not extend the
// side-view motion table or its sparse indices for moving triles.
constexpr unsigned FindBegin=Dynamic+256,FindCount=17,FindEnd=FindBegin+FindCount;
inline bool articulated(unsigned object){
    return (object>=Dynamic&&object<FindBegin) || object==Windmill || object==LesserGate ||
           (object>=Lid&&object<Recess) || (object&&object<Windmill);
}
// The largest exported sky uses 962 runs. Validate both packing and reading.
constexpr unsigned CloudRuns=1024;
struct CloudSpan { uint8_t y,x,end,alpha; };
// The low bit retains the old animation flag. A zero high field denotes a
// pre-backdrop cartridge, whose clouds still end at the same byte.
struct SkyChunk {
    uint16_t width,height,colors,table,palette,wide;
};
struct SkyPlanes {
    static constexpr unsigned Capacity=44*1024;
    uint32_t tint[24];
    SkyChunk layer[8];
    uint16_t count,reserved;
};

struct SkyAsset {
    struct Mask { uint16_t begin,end,width,height; } mask[8];
    uint32_t color[24][8];
    unsigned stars,changing;
};
struct NightPoint { uint16_t x;uint8_t y,bright; };
struct Listing {
    Header info;
    unsigned fixed,local,size,assets,mesh,faces,patterns,weather;
    uint16_t mobileFaces,mobilePatterns;
    Sheet view[Views];
};
struct Index {
    unsigned magic,hero,script,letters,letterCount;
    unsigned fixedBytes,cels,treasures,hexa,letter,stationery,stars,starCount;
    Listing levels[LocationCount];
};
struct Local {
    unsigned movable[5],planes,roofCount,warpTarget,bodies,shapes,actions,beams;
    float minimumY,maxWidth;
    Vec3 flyover,gateOrigin;
    Horizon sky;
    Projection views[4];
    // Bit 0 keeps the original mobile-climb layout. In the two waterfall
    // rooms bit 1 adds the 288-frame sheet after the collision tables.
    static constexpr unsigned Mobile=1,Water=2,Islands=4,Projected=8,Temple=16,Sight=32,PackedAtlas=64,Split=128;
    static constexpr unsigned Gates=1u<<31;
    unsigned flags;
};
// Mobile geometry and materials are still a contiguous raw prefix for
// the side renderer. Only the stationary suffix of a fully resident
// glasses atlas can be compressed. No decompression occurs on a turn.
struct AtlasPages {
    static constexpr unsigned Count=256,Directory=512,BufferBytes=Directory+Count*sizeof(Pattern);
    static_assert(Count*sizeof(Pattern)<65536&&32768/Count*2<=Directory);
    static unsigned prefix(const Listing& e){
        return e.faces*sizeof(Face)+e.mobilePatterns*sizeof(Pattern);
    }
    static unsigned raw(const Listing& e){
        return e.faces*sizeof(Face)+e.patterns*sizeof(Pattern);
    }
    static unsigned length(const Listing& e,const Local& l){
        return l.flags&Local::PackedAtlas?((l.flags&~Local::Gates)>>8)*512:bufWidth(raw(e));
    }
    static unsigned chunk(unsigned remaining){
        return remaining<Count?remaining:Count;
    }
};

// One optional directory after the padded perspective mesh. Each key
// is a sightPoint in 1/64 world units. The following sector-aligned
// tables have four bits per face for priority and conservative coverage.
struct SightDirectory {
    // Keep the first sector identical to the original directory. Large
    // rooms get another sector per 64 stops, only when they need it.
    static constexpr unsigned First=63,More=5,Capacity=First+64*More;
    // Bit 2 is the coverage proof. The two overlapping primary
    // classes use bit 3. Neither can hide a wall on its own.
    static constexpr unsigned Hidden=4,Overlap=8,Nested=9;
    unsigned count;
    int16_t positions[First][3];
    uint16_t lengths[First];
    unsigned reserved;
    struct Sector {
        int16_t positions[64][3];
        uint16_t lengths[64];
    } extra[More];
    int16_t* point(unsigned i){
        if(i<First)return positions[i];
        i-=First;
        return extra[i>>6].positions[i&63];
    }
    // Zero denotes a raw page. Compressed pages are independently
    // sector aligned, so visiting a doorway only reads its own data.
    uint16_t& packed(unsigned i){
        if(i<First)return lengths[i];
        i-=First;
        return extra[i>>6].lengths[i&63];
    }
    unsigned bytes()const{return (1+(count>>6))*512;}
    unsigned offset(unsigned index,unsigned stride){
        unsigned n=bytes();
        for(unsigned j=0;j<index;++j){
            unsigned size=packed(j);
            n+=size?bufWidth(size):stride;
        }
        return n;
    }
    static unsigned stride(unsigned n){return bufWidth((n+1)>>1);}
    // A matched key also has to select exactly the same integer trixel
    // as Scope::load. Do not round a value just below the next half up.
    static int key(float x){
        float bias=x<0?-.5f:.5f;
        int cell=int(x*16+bias)*4;
        int sub=int(x*64+bias);
        // Rounding half a trixel is away from zero. On the negative
        // side the lower tie would move to the next cell if decoded
        // and used again. The stored key must be its own round-trip.
        if(x<0&&sub<cell-1)return cell-1;
        return sub>cell+1?cell+1:sub;
    }
};
static_assert(sizeof(SightDirectory::Sector)==512);
static_assert(sizeof(SightDirectory)==(SightDirectory::More+1)*512);
struct Hero {
    unsigned palette[256];
    Sequence ranges[2][ClipCount];
    float times[2][ClipCount];
};
constexpr unsigned HexSize=112,HexSteps=48,HatSize=40;
// Model pairs and the glitch sheet follow the 610 inventory tiles.
constexpr unsigned CellSteps=96,CellWidth=32,CellBytes=CellWidth*CellWidth*4;
constexpr unsigned EndCells=610*8192,EndNoise=EndCells+CellSteps*CellBytes;
constexpr unsigned Magic=0x35434446;
static_assert(sizeof(Story)==184792&&sizeof(Stamp)==12&&sizeof(Graphic)==8);
}
