#pragma once
#include "format.hpp"
#include "packed.hpp"
namespace village {
using namespace bedroom;
constexpr int W=1024,H=1440,Steps=5,Angles=4*Steps;
constexpr int OriginX=32, OriginZ=34, Top=90, Unit=16;
constexpr int Tile=8, Rows=H/Tile;
struct Axis {
    int32_t cosine,sine; // Q12. Horizontal camera basis is (cos, -sin).
    int u(int x,int z) const {return (x*cosine-z*sine+2048)>>12;}
    int d(int x,int z) const {return (x*sine+z*cosine+2048)>>12;}
    int x(Vec3 p) const {
        return W/2+u(int(p.x*Unit+.5f)-OriginX*Unit,int(p.z*Unit+.5f)-OriginZ*Unit);
    }
    int depth(Vec3 p) const {
        return d(int(p.x*Unit+.5f)-OriginX*Unit,int(p.z*Unit+.5f)-OriginZ*Unit);
    }
};
inline int row(float y) {return Top*Unit-int(y*Unit+.5f);}
struct Strip {
    uint32_t first;
    uint16_t x,count;
};
struct SpriteFrame {
    uint32_t offset;
    uint16_t end;
    uint8_t w,h;
};
struct Resident {
    Vec3 pos;
    uint16_t first,slot,duration;
    uint8_t kind,flags;
    uint16_t talk,talkTime,firstPage,pages;
    int16_t dx,dz;
    uint16_t sprite;
    uint16_t walk,walkTime;
    uint8_t npc,voice;
};
constexpr unsigned MillSteps=80,MillGroup=16,MillBase=260*1024;
constexpr unsigned MaxPatrols=16;
constexpr int PrologueHomes=5, Homes=9, InsideSteps=3, Poses=4*InsideSteps;
// The largest decompressed block is the 313124-byte introduction.
 // compress() also checks this bound for every mill packet and room.
constexpr unsigned WorkSize=308*1024;
constexpr unsigned OutdoorBytes=256*944,IndoorBytes=256*896;
constexpr unsigned GoldTex=262144-6*8*8*2,AntiTex=GoldTex-6*16*16*2,PaperTex=AntiTex-2*64*64*2;
// In first person the field rasterizer is idle. Stage's unused tail
// holds the animated billboards until the next display blank.
constexpr unsigned ActorBuffer=WorkSize-24*1024;
constexpr unsigned FirstSky=ActorBuffer-256*192; // indexed sky while B holds the last side view
static_assert(GoldTex-OutdoorBytes<=WorkSize-ActorBuffer&&PaperTex-IndoorBytes<=WorkSize-ActorBuffer);
struct Stage {
    alignas(4) uint8_t bytes[WorkSize];
    template<class T> T* at(unsigned offset) {return reinterpret_cast<T*>(bytes+offset);}
    template<class T> const T* at(unsigned offset) const {return reinterpret_cast<const T*>(bytes+offset);}
};
struct Block {
    unsigned src,packed,bytes;
};
// Hardware texture pages. Each square stores a palette and its UV cell.
// Plane positions use the same 1/16 block unit as the platform renderer.
struct Square {
    int16_t plane;
    int8_t a,b;
    uint16_t uv,material;  // 13-bit cell, size, transform, palette & axis
    enum : unsigned { Full=8192, Cover=16384, Rotor=32768 };
    enum : unsigned { Positive=8192, Negative=16384, Mirror=32768, Palette=8191 };
};
// Exact opaque rectangles in the static image, in 2-trixel increments.
// depth holds plane * 4 + axis. The high bit of w/h selects a winding.
struct Shield {
    int16_t depth,x,y;
    uint8_t w,h;
    static constexpr unsigned Max=1856;
    unsigned area()const{return (w&127)*(h&127);}
};
static_assert(sizeof(Shield)==8);
struct Scene {
    Block bitmap,palettes,squares;
    unsigned count;
    uint16_t gate[2],lift[5];
    uint16_t panels[Homes+1]; // half-open ranges of removable door panels
    // Two former padding bytes describe the on-cartridge square order.
    // Older packs keep their interleaved records and plain 4bpp atlas.
    uint16_t format;
    static constexpr uint16_t Channels=0x5d70,Compact=1;
    static constexpr unsigned WideCells=6912;
    bool planar() const {return (format&~Compact)==Channels;}
};
static_assert(sizeof(Scene)==76);
struct Change {
    Block pixels;
    int16_t left,top;
    uint16_t w,h;
    static constexpr unsigned Limit=4096;
};
// Rotate about the chest's own local X axis. Coordinates are in 1/256
// units, shared by the projection packer and the DS vertex stream.
struct CoverPose {
    int origin[3],side;
    void set(const Item& item) {
        origin[0]=int(item.pos.x*256);origin[1]=int(item.pos.y*256);origin[2]=int(item.pos.z*256);
        side=item.side;
    }
    void open(int* p) const {
        int d=(side&1)?0:2,sign=side&2?-1:1;
        int y=p[1]-origin[1],z=(p[d]-origin[d])*sign;
        p[1]=origin[1]-64+((2896*(z-y)+2048)>>12);
        p[d]=origin[d]+sign*(-352+((-2896*(y+z)+2048)>>12));
    }
};
struct View {
    Block image;
    int16_t left,top;
    uint16_t w,h;
};
struct Roles {
    unsigned sprites,profiles,clips,frames,starts;
};
struct Cast {
    Roles roles;
    unsigned frames,pixels,count;
    Resident people[32];
};
struct Interior {
    Header info;
    Projection planes[4];
    float maxWidth,minimumY;
    Door door;
    int fragment;
    Secret pattern;
    Item reward;
    Block data;
    View views[Poses];
    Resident resident;
    Roles roles;
    unsigned frames,pixels;
};
struct LetterShape {
    uint16_t code;
    int8_t left,top;
    uint8_t width,height,advance,reserved;
    uint32_t rows[18];
};
struct Line {
    char16_t name[24],text[192];
    uint16_t focus,wait,source,delay;
};
// Projected offsets in 1/256 LCD pixels, relative yaw in 1/4096 radians.
struct DotKey {
    static constexpr unsigned Stride=4;
    int16_t x,y,yaw;
};
struct Script {
    Shot path[16];
    Volume mail,summit;
    Vec3 start,sights[3];
    unsigned elder,letter,stationery,capsule,keyFrames,firstDot,dotCount,firstElder,elderCount;
    float insertAt;
    Vec3 vase;
    unsigned vasePixels;
    unsigned flight,flightCount;
};
struct Star {uint16_t x;uint8_t y,bright;};
struct Streak {uint8_t y,left,right,alpha;};
struct Coverage {unsigned source;uint16_t count,width;};
struct Puff {int16_t phi,height;uint8_t mask,layer;};
struct Weather {
    unsigned color[24][8],starColor[2],stars,count;
    Puff clouds[64];
    Coverage mask[8];
};
struct Pack {
    Script script;
    uint32_t motions,movable,movingRange[5];
    Change gateOpen[Angles];
    View lifts[4][Angles];
    Weather weather;
    Scene scenes[Homes+1];
    Header info;
    Projection views[4];
    float maxWidth,minimumY;
    unsigned home;
    uint32_t platforms,climbs,doors;
    uint32_t heroFrames,heroPixels;
    Sequence ranges[ClipCount];
    float durations[ClipCount];
    Pixel palette[256],actorColors[256];
    Axis axis[Angles],insideAxis[Poses];
    uint8_t turn[27],interiorTurn[27],crossing[40];
    Strip strips[Angles][Rows];
    uint32_t depthBase[4],tiles,index,colors,depthIndex,depths,depthBlocks,rough;
    Block opening,field;
    Cast village;
    Interior rooms[Homes];
    Block drawings[Homes+1];
    unsigned font,glyphCount,pages,icons;
    Item keys[2];
    Tunnel fireplace;
    Change doorsOpen[Angles][Homes],lidOpen[Angles+Poses];
    Vec3 hub;
    int rotationSign;
    unsigned rotor[MillSteps],rotorPalette,rotationPeriod;
    Block mill[MillSteps/MillGroup];
    Axis spin[256];
    Item bits[8];
    Item paper;
    unsigned goldFaces,antiFaces,pagesOfMap;
    void load(Block block,Stage& stage,unsigned offset=0) const {
        // The build checks both the exact decompressed bytes and arena bounds.
        packed::decode(get<uint8_t>(block.src),block.packed,stage.bytes+offset,block.bytes);
    }
    template<class T> const T* get(unsigned offset) const {
        return reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(this)+offset);
    }
    // Table<T> in the shared player uses T* even for read-only views.
    template<class T> T* table(unsigned offset) const {
        return const_cast<T*>(get<T>(offset));
    }
    int cell(int angle,int x,int y) const {
        if(unsigned(y)>=Rows) return -1;
        auto& s=strips[angle][y];
        return unsigned(x-s.x)<s.count ? int(s.first)+x-s.x : -1;
    }
    unsigned tile(int angle,int x,int y) const {
        int i=cell(angle,x,y);
        return i<0?0:get<uint16_t>(tiles)[i];
    }
    // Exact per-pixel coverage and depth in all playable views. During
    // turns use an 8x8 estimate only for actors, never for collisions.
    int depth(int angle,int x,int y) const {
        int i=cell(angle,x>>3,y>>3);
        if(i<0) return -512;
        uint8_t z;
        if(angle%Steps) z=get<uint8_t>(rough)[i];
        else {
            auto slot=get<uint16_t>(depthIndex)[depthBase[angle/Steps]+i-strips[angle][0].first];
            auto quad=get<uint16_t>(depths)[slot*4+((y>>1)&2)+((x>>2)&1)];
            z=get<uint8_t>(depthBlocks)[quad*16+(y&3)*4+(x&3)];
        }
        return (int(z)-128)*4;
    }
};
}
