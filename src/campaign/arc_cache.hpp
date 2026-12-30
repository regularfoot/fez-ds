#pragma once
#include "catalog.hpp"
#include "tile_decode.hpp"
#include "../dsi/extra.hpp"

namespace campaign::turns {
inline unsigned camera(unsigned pose){return (pose>>1)+((pose&1)?Views:0);}
inline unsigned pose(unsigned camera){return camera<Views?camera*2:2*(camera-Views)+1;}

// A DS reads just a short run of tiles near the viewport. The DSi
// can also stage both neighbouring quarters in the spare work arena.
// Scope owns the same region while looking around. Drop all tags on
// return even when the room and the camera have not changed.
struct Staging {
    static constexpr unsigned Start=256*sizeof(Tile),Capacity=twl::WorkBytes-Start;
    static constexpr unsigned Half=Views,Full=Views*2;
    static constexpr unsigned Narrow=(Capacity/Full)&~511u,Wide=Narrow*2;
    static_assert(Start+Full*Narrow<=twl::WorkBytes&&Start%512==0);
    uint8_t* mem=nullptr;
    unsigned width=0;
    struct Tag {
        unsigned key,filled,next,count;
        int left,top;
    };
    struct Sample {
        Tile image;
        unsigned opaque,used;
    };
    static_assert(Wide/sizeof(Sample)<256);
    // Each of the ten intermediate views has a disjoint series of
    // optional decoded tiles. No loan is ever required for correctness.
    static constexpr unsigned Extras=twl::RomCache::Pages/(Half-2);
    static_assert(sizeof(Sample)<=twl::RomCache::Page);
    static unsigned spare(unsigned id,unsigned n){
        return n*(Half-2)+(id<6?id-1:id-2);
    }
    twl::RomCache loans{};
    Tag tag[Full];
    // Stop projecting every diagonal once the idle camera is warm.
    // These are screen pixel coordinates, not simulation ticks.
    unsigned ready=0;
    int lastX=0,lastY=0,lastZ=0;
    bool settled(unsigned view,int x,int y,int z)const{
        return ready==view+1&&lastX==x&&lastY==y&&lastZ==z;
    }
    void settle(unsigned view,int x,int y,int z){
        ready=view+1;lastX=x;lastY=y;lastZ=z;
    }
    void reset(uint8_t* base,unsigned peak){
        mem=base?base+Start:nullptr;
        loans=base?twl::cache():twl::RomCache{};
        loans.newRoom();
        ready=0;
        // A wide slot also leaves room for more uncompressed pixels.
        // Small rooms can keep all four quarters without evictions.
        width=peak>48*1024?Wide:Narrow;
        memset(tag,0,sizeof tag);
        for(unsigned j=0;j<=Full;++j)begin[j]=j*width;
    }
    unsigned begin[Full+1];
    unsigned roomFor(unsigned index)const{
        unsigned n=slot(index);
        return begin[n+1]-begin[n];
    }
    // Reserve the actual compressed sizes of opposite cameras first.
    // The aligned views use the normal tile pool, so divide spare bytes
    // between diagonals only. A compact room that can keep every decoded
    // tile keeps a full circle, otherwise use two adjacent quarters.
    template<class Get>
    void arrange(Get get){
        if(!mem)return;
        unsigned full=0,need[Half],maximal=0;
        for(unsigned j=0;j<Half;j++){
            unsigned bytes=0;
            for(unsigned k=0;k<2;k++){
                const auto& s=get(camera(j+k*Half));
                if(s.bytes>Capacity||s.count>s.bytes/sizeof(Stamp))return;
                unsigned n=s.bytes;
                full+=n;
                if(j%6){
                    n+=afterMap(s);
                    unsigned entries=s.count>255?255:s.count;
                    full+=afterMap(s)+entries*sizeof(Sample);
                }
                if(n>bytes)bytes=n;
            }
            need[j]=(bytes+511)&~511u;
            maximal+=need[j];
        }
        if(maximal>Capacity)return;
        unsigned at=0;
        if(full<=Capacity-511*Full){
            width=Narrow;
            for(unsigned k=0;k<Full;k++){
                const auto& s=get(camera(k));
                unsigned entries=s.count>255?255:s.count;
                unsigned n=s.bytes;
                if(k%6)n+=afterMap(s)+entries*sizeof(Sample);
                at+=(n+511)&~511u;
                begin[k+1]=at;
            }
        }else{
            width=Wide;
            unsigned bonus=((Capacity-maximal)/(Half-2))&~511u;
            for(unsigned j=0;j<Half;j++){
                at+=need[j]+(j%6?bonus:0);
                begin[j+1]=at;
            }
        }
    }
    unsigned slot(unsigned index)const{
        unsigned p=pose(index);
        return (width==Wide&&p>=Half)?p-Half:p;
    }
    bool complete(unsigned index,const Sheet& s)const{
        auto& t=tag[slot(index)];
        return mem&&s.bytes&&t.key==index+1&&t.filled==s.bytes;
    }
    template<class Read>
    uint8_t* acquire(unsigned index,const Sheet& s,unsigned room,Read read,bool ahead=false){
        if(!mem||!s.bytes||s.bytes>roomFor(index))return nullptr;
        unsigned n=slot(index);
        Tag& t=tag[n];
        uint8_t* data=mem+begin[n];
        if(t.key!=index+1){
            ready=0;
            t={index+1,0,0,0,0,0};
        }
        unsigned bytes=s.bytes-t.filled;
        if(!bytes)return data;
        if(ahead&&bytes>8192)bytes=8192;
        if(!read(room+s.start+t.filled,data+t.filled,bytes))return nullptr;
        t.filled+=bytes;
        return t.filled==s.bytes?data:nullptr;
    }
    // Use only the tail left after a complete compressed sheet. A
    // lookup is by immutable camera and tile index, never screen-space
    // position. Motion, depth and visibility are reapplied every frame.
    static unsigned afterMap(const Sheet& s){return (s.count+3)&~3u;}
    const Sample* find(unsigned index,const Sheet& s,unsigned n)const{
        if(!mem)return nullptr;
        auto id=slot(index);
        const auto& t=tag[id];
        if(!t.count||t.key!=index+1||n>=s.count)return nullptr;
        auto map=mem+begin[id]+s.bytes;
        unsigned hit=map[n];
        if(!hit||hit>t.count)return nullptr;
        unsigned local=(roomFor(index)-s.bytes-afterMap(s))/sizeof(Sample);
        if(hit>local)return reinterpret_cast<const Sample*>(loans.loan(spare(id,hit-1-local)));
        return reinterpret_cast<const Sample*>(map+afterMap(s))+hit-1;
    }
    template<class Rows,class Stop>
    bool decode(unsigned index,const Sheet& s,int x,int y,Rows rows,Stop stop){
        if(!mem||!s.bytes||s.bytes>roomFor(index)||s.count>s.bytes/sizeof(Stamp)||
           s.bytes+afterMap(s)+sizeof(Sample)>roomFor(index))return false;
        unsigned id=slot(index);
        auto& t=tag[id];
        if(t.key!=index+1||t.filled!=s.bytes)return false;
        auto data=mem+begin[id];
        auto map=data+s.bytes;
        auto list=reinterpret_cast<const Stamp*>(data);
        auto samples=reinterpret_cast<Sample*>(map+afterMap(s));
        unsigned local=(roomFor(index)-s.bytes-afterMap(s))/sizeof(Sample);
        unsigned limit=local;
        if(width==Wide&&loans.index&&id%6)limit+=Extras;
        if(limit>255)limit=255;
        if(!t.next||unsigned(x-t.left+24)>48||unsigned(y-t.top+24)>48){
            memset(map,0,s.count);
            t.next=t.count=0;t.left=x;t.top=y;
        }
        // Heavy multilayer rooms can exceed the optional tile budget.
        // Cover the viewport before spending spare entries on its rim.
        bool crowded=s.count>limit;
        unsigned done=0,end=crowded?s.count*2:s.count;
        while(t.next<end&&t.count<limit){
            unsigned n=t.next++;
            bool rim=n>=s.count;
            if(rim)n-=s.count;
            const Stamp& item=list[n];
            if(item.x<=x-40||item.x>=x+264||item.y<=y-40||item.y>=y+200)continue;
            if(crowded&&rim==(item.x>x-32&&item.x<x+256&&item.y>y-32&&item.y<y+192))continue;
            Sample* next=nullptr;
            if(t.count<local)next=samples+t.count;
            else{
                while(t.count<limit){
                    next=reinterpret_cast<Sample*>(loans.borrow(spare(id,t.count-local)));
                    if(next)break;
                    ++t.count;
                }
                if(!next)break;
            }
            Sample& entry=*next;
            if(item.offset>s.bytes||item.bytes>s.bytes-item.offset||
               !tileDecode(data+item.offset,item.bytes,
                           reinterpret_cast<uint8_t*>(&entry.image),sizeof(Tile))){
                t.next=end;break;
            }
            entry.opaque=rows(entry.image,&entry.used);
            map[n]=uint8_t(++t.count);
            if(++done>=12||stop())break;
        }
        return done!=0;
    }
    template<class Get,class Read,class Work>
    bool prepare(unsigned center,unsigned room,Get get,Read read,Work work){
        if(!mem)return false;
        bool decoded=false;
        unsigned count=width==Wide?Half:Full;
        // First +15, -15, +30, -30, ... . Do not evict the active
        // cardinal view, even on maps that only fit twelve sheets.
        for(unsigned j=1;j<count;j++){
            unsigned delta=(j&1)?(j+1)/2:Full-j/2;
            unsigned a=camera((pose(center)+delta)%Full);
            const auto& s=get(a);
            const auto& t=tag[slot(a)];
            if(!s.bytes||s.bytes>roomFor(a))continue;
            if(t.key!=a+1||t.filled!=s.bytes){
                acquire(a,s,room,read,true);
                return true;
            }
            // ARM9 can decode a ready view while ARM7 is reading
            // another. Never delay the next transfer for a batch of
            // already resident tiles, or decode a partial transfer.
            if(!decoded&&(a>=Views||a%3))decoded=work(a,s);
        }
        return decoded;
    }
    template<class Get,class Read>
    void prepare(unsigned center,unsigned room,Get get,Read read){
        prepare(center,room,get,read,[](unsigned,const Sheet&){return false;});
    }
};
}
