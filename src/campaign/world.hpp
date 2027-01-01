#pragma once
#include "catalog.hpp"
#include "arc_bank.hpp"
#include "arc_cache.hpp"
#include "../dsi/extra.hpp"
#ifdef FEZ_DS_ISLANDS
#include "packed.hpp"
#include "island.hpp"
#endif
#include "../village/calendar.h"
#include <string.h>
namespace campaign {
#ifdef FEZ_FULL
inline unsigned pendingIntro;
#endif
extern bool fetch(unsigned offset,void* ptr,unsigned count);
[[noreturn]] void fault(int id);
struct Cursor {
    uint8_t* p;
    template<class T>T* take(unsigned count=1){
        T* first=reinterpret_cast<T*>(p);
        p+=(sizeof(T)*count+3)&~3;
        return count?first:nullptr;
    }
    template<class T,unsigned N>void bind(Table<T,N>& dst,unsigned n){
        if(n>N)fault(4);
        dst.data=take<T>(n);
    }
};
// Full-resolution colour and depth around the scroll window. Only
// allocate this in rooms with enough unused map memory. Each line
// indexes runs of covered pixels so animated sky remains untouched.
struct ScrollLayer {
    static constexpr int W=320,H=256,Runs=4096;
    Pixel ink[W*H];
    int16_t depth[W*H];
    // A group of scanlines can be replaced without moving the runs
    // of the other groups. Each group has its own end sentinel.
    static constexpr unsigned Step=8,Group=Runs*Step/H;
    static_assert(!(H&(H-1)) && H%Step==0 && Group*(H/Step)==Runs);
    uint16_t start[H+H/Step];
    struct Run {uint16_t l,r;} range[Runs];
};
struct WorldBank {
    alignas(8) uint8_t permanent[112*1024],area[Reserve];
#ifdef FEZ_DS_CLIP_TABLE
    // A clip has the same lifetime as the frames in area[]. Its cached
    // length is rebuilt with the frame table on each room change.
    float duration[128];
#endif
    unsigned level=~0u,orientation=~0u;
    bool hasTurns=false;
    turns::Quarter extra;
    bool aligned()const{return orientation<Views&&orientation%3==0;}
    const Sheet& sheet(unsigned a){
        return a<Views?entry().view[a]:extra.view[a-Views];
    }
    Index& catalog(){return *reinterpret_cast<Index*>(permanent);}
    Listing& entry(){return catalog().levels[level];}
    Font* letters(){return reinterpret_cast<Font*>(permanent+catalog().letters);}
#ifdef FEZ_FULL
    __attribute__((noinline,optimize("Os")))
#endif
    void boot(Game& g){
#if defined(FEZ_DS_ORDER) && !defined(FEZ_FULL)
        // Host probes can run the simulation without constructing a Viewer.
        alignas(Platform) static uint16_t order[OrderWords];
        projectionOrder=order;
#endif
        if(!fetch(0,permanent,sizeof(Index))||catalog().magic!=Magic)fault(1);
        auto& m=catalog();
        if(m.fixedBytes>sizeof permanent||!fetch(0,permanent,m.fixedBytes))fault(2);
#ifdef FEZ_DS_ISLANDS
        // Previous cartridges have no marker after Index. Let the donor
        // simulation take the original, shorter fade if there is no art.
        g.hasLandscapes=m.letter>=sizeof(Index)+4 &&
            *reinterpret_cast<const unsigned*>(permanent+sizeof(Index))==IslandPack;
#endif
#ifdef FEZ_FULL
        // Read dialogue once, from the language bank in campaignMain.
        // Even the primary font can wrap the Hexahedron differently.
        constexpr unsigned first=__builtin_offsetof(Story,pages);
        constexpr unsigned last=__builtin_offsetof(Story,nodeCount);
        if(!fetch(m.script,&g.story,first)||
           !fetch(m.script+last,&g.story.nodeCount,sizeof(Story)-last))fault(2);
#else
        if(!fetch(m.script,&g.story,sizeof(Story)))fault(2);
#endif
        g.letterText=reinterpret_cast<const char16_t*>(permanent+m.letter);
        auto& hero=*reinterpret_cast<Hero*>(permanent+m.hero);
        memcpy(gomez.palette,hero.palette,sizeof hero.palette);
        memcpy(gomez.ranges,hero.ranges,sizeof hero.ranges);
        memcpy(gomez.duration,hero.times,sizeof hero.times);
        gomez.cels.data=reinterpret_cast<GomezLibrary::Cel*>(&hero+1);
        for(unsigned i=0;i<LocationCount;i++){
            auto& e=m.levels[i];auto& r=g.levels[i];
            auto& h=r.info=e.info;
            if(h.location!=i||e.size>=Reserve)fault(3);
            Cursor c{permanent+e.fixed};
            c.bind(r.doors,h.portals);c.bind(r.items,h.items);
            c.bind(r.secrets,h.secrets);c.bind(r.tunnels,h.tunnels);
            r.bands=&g.bands;
        }
        g.flow.screen=Screen::Play;
        g.replayEpoch=1;
    }
#ifdef FEZ_FULL
// Do not inline the loader into the terrain pass on ARM9.
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
#ifdef FEZ_DS_ISLANDS
    // While only the distant panorama is visible the outgoing tile cache
    // and moving meshes are disposable. Stream the following room here in
    // order: local tables + artwork, face prefix, material prefix. The
    // destination panorama expands by at most 640 KiB between the artwork
    // and faces. Leave another sector for the aligned material array.
    struct Ahead { unsigned target=~0u,offset=0,bytes=0; } ahead;
    void approach(unsigned target,unsigned budget){
        auto& next=catalog().levels[target];
        if(ahead.target!=target){
            auto base=assetEnd+bufWidth(islandBytes);
            ahead={target,base<640*1024+512?640*1024+512:base,0};
        }
        unsigned done=ahead.bytes,room=Reserve-ahead.offset-done;
        if(!room)return;
        unsigned head=next.view[0].start,faces=next.mobileFaces*sizeof(Face);
        unsigned pos=next.local,n;
        if(done<head){n=head-done;pos+=done;}
        else if(done-head<faces){n=faces-(done-head);pos+=next.mesh+done-head;}
        else{
            unsigned k=done-head-faces,total=next.mobilePatterns*sizeof(Pattern);
            if(k>=total)return;
            n=total-k;pos+=next.mesh+next.faces*sizeof(Face)+k;
        }
        if(n>room)n=room;
        if(n>budget)n=budget;
        if(fetch(pos,area+ahead.offset+done,n))ahead.bytes+=n;
    }
#endif
    // A fast or skipped animation may leave only a prefix available.
    // Read the rest from the same ROM offsets as a normal door.
    __attribute__((noinline)) bool arrive(unsigned pos,void* out,unsigned n,unsigned offset){
#ifdef FEZ_DS_ISLANDS
        if(ahead.target==level&&ahead.bytes>offset){
            unsigned count=ahead.bytes-offset;
            if(count>n)count=n;
            memmove(out,area+ahead.offset+offset,count);
            if(count==n)return true;
            out=static_cast<uint8_t*>(out)+count;pos+=count;n-=count;
        }
#else
        (void)offset;
#endif
        return fetch(pos,out,n);
    }
    void load(Room& r){
#ifdef FEZ_DS_LIFTS
        // Every room reuses the same arena, even on a reload.
        invalidateLiftContacts();
#endif
        auto& h=r.info;level=h.location;orientation=~0u;
        if(hasTurns&&!fetch(turns::Extra+level*512,&extra,sizeof extra))fault(5);
        auto& e=entry();
        // Keep the ROM palette immutable. A pipe or a loaded save can
        // change it even when the current animation cel stays the same.
        auto palette=fez::light::playerPalette(r);
        auto& hero=*reinterpret_cast<const Hero*>(permanent+catalog().hero);
        for(unsigned j=0;j<256;j++)
            gomez.palette[j]=fez::light::playerColor(hero.palette[j],palette);
        if(!arrive(e.local,area,e.size,0))fault(5);
        Cursor c{area};
        const auto& m=*c.take<Local>();
#ifdef FEZ_DS_PROJECTED
        r.initialProjection=(m.flags&Local::Projected)!=0;
#endif
#ifdef FEZ_DS_SORTED_SIDES
        r.sortedSides=0;
#endif
        memcpy(r.views,m.views,sizeof m.views);
        memcpy(r.movingRange,m.movable,sizeof m.movable);
        // The lower halves retain the five original room boundaries.
        // On current packs the upper four carry the lift/rotor split.
        if(m.flags&Local::Split)for(unsigned j=0;j<4;++j){
            r.movingRange[j]&=65535;
#ifdef FEZ_DS_SPLIT
            r.rotatingStart[j]=m.movable[j]>>16;
            if(r.rotatingStart[j]<r.movingRange[j]||
               r.rotatingStart[j]>(m.movable[j+1]&65535))fault(6);
#endif
        }
        r.minimumY=m.minimumY;r.maxWidth=m.maxWidth;r.flyover=m.flyover;r.sky=m.sky;
        r.warpTarget=m.warpTarget;r.gateOrigin=m.gateOrigin;
        r.planeCount=m.planes;r.roofCount=m.roofCount;r.bodyCount=m.bodies;
        r.shapeCount=m.shapes;r.actionCount=m.actions;r.beamCount=m.beams;
        c.bind(r.platforms,h.platforms);c.bind(r.movable,m.movable[4]);
        c.bind(r.clips,h.clips);c.bind(r.frames,h.frames);
        c.bind(r.climbs,h.climbs);c.bind(r.initialClimbs,(m.flags&Local::Mobile)?h.climbs:0);
        c.bind(r.sprites,h.sprites);c.bind(r.passages,level==AreaCrypt?Room::CryptCount:0);
        // These are derived indices set by the source room loader. On DS
        // the tables are mapped directly, so reconstruct them on load.
        explosion=geyser=nullptr;
        for(unsigned i=0;i<h.sprites;i++)if(r.sprites[i].type==EffectSprite){
            if(r.sprites[i].id==15)explosion=&r.sprites[i];
            if(r.sprites[i].id==16)geyser=&r.sprites[i];
            if(r.sprites[i].id==21)r.eyepiece=i;
            if(r.sprites[i].id==24)r.display=i;
        }
        c.bind(r.motions,h.motions);c.bind(r.beams,m.beams);c.bind(r.planes,m.planes);
        c.bind(r.profiles,r.profileCount());c.bind(r.bodies,m.bodies);c.bind(r.shapes,m.shapes);
        c.bind(r.actions,m.actions);c.bind(r.regions,r.regionCount());c.bind(r.roofs,m.roofCount);
        auto used=unsigned(c.p-area);
        if(used>e.size||((m.flags&Local::Water)&&sizeof(Cascade)>e.size-used))fault(6);
        c.bind(r.cascade,(m.flags&Local::Water)?1:0);
#ifdef FEZ_DS_CLIP_TABLE
        if(h.clips>sizeof duration/sizeof duration[0])fault(4);
        r.duration.data=duration;
#endif
        for(unsigned i=0;i<h.clips;i++){
            float total=0;
            for(unsigned j=0;j<r.clips[i].count;++j)total+=r.frame(i,j).seconds;
            r.duration[i]=total;
        }
        quarters=watching=false;
#ifdef FEZ_DS_SEALED
        r.sealingBodies=false;
#endif
        for(unsigned j=0;j<r.bodyCount;j++){
            auto actor=r.bodies[j].actor;
            if(actor==RotatingGroup)quarters=true;
            if(actor==Watcher)watching=true;
#ifdef FEZ_DS_SEALED
            if(actor==Breakable||actor==PermanentWall||actor==TntWall)r.sealingBodies=true;
#endif
        }
#ifdef FEZ_DS_SPLIT
        // Previously exported cartridges have an unsplit movable list.
        if(!(m.flags&Local::Split))for(unsigned j=0;j<4;++j){
            if(quarters)r.indexMovable(j);
            else r.rotatingStart[j]=r.movingRange[j+1];
        }
#endif
        r.bands->base=nullptr;
        resetView();
#ifdef FEZ_DS_ISLANDS
        if(ahead.target==level&&ahead.bytes>e.view[0].start)loadPieces();
        ahead={};
#endif
    }
    // The exported face prefix is sorted by object. Build boundaries
    // once at load, including the first frame after leaving first person.
    uint16_t groupEnds[384];
    unsigned groups=0;
    struct Extent {int16_t x,y;uint16_t radius;};
    Extent extent[64];
    bool extents=false;
    Face* pieces=nullptr;
    Pattern* materials=nullptr;
    unsigned assetEnd=0;
#ifdef FEZ_DS_ISLANDS
    const IslandPage* islands=nullptr;
    unsigned islandBytes=0;
    void readIslands(unsigned first,unsigned peak,unsigned mobile){
        auto start=entry().size;
        if(first<=start+sizeof(IslandBlock)||assetEnd!=first)fault(17);
        auto& b=*reinterpret_cast<const IslandBlock*>(area+start);
        if(b.raw<sizeof(IslandPage)||b.raw>640*1024||b.packed>first-start-sizeof(b)||
           first+bufWidth(b.raw)+mobile+peak>Reserve)fault(17);
        auto dst=area+first;
        if(!packed::decode(area+start+sizeof b,b.packed,dst,b.raw))fault(17);
        islands=reinterpret_cast<const IslandPage*>(dst);
        if(!islands->count||islands->count>4)fault(17);
        unsigned begin=0;
        for(unsigned j=0;j<islands->count;j++){
            auto& view=islands->face[j];
            if(view.side>3||view.end<=begin||view.end>768||
               sizeof(IslandPage)+view.end*sizeof(IslandStrip)>b.raw)fault(17);
            for(;begin<view.end;begin++){
                auto& strip=islands->strips()[begin];
                if(strip.texels>b.raw||(strip.texels&1)||!strip.w||strip.w>512||
                   !strip.h||strip.h>512||strip.w*strip.h*2u>b.raw-strip.texels)fault(17);
            }
        }
        islandBytes=b.raw;
        landscape+=bufWidth(b.raw);
    }
#endif
    TempleViews wide{};
    bool stone=false;
    const uint8_t* wideData()const{return area+assetEnd;}
    void readTemple(){
        auto end=catalog().hexa-bufWidth(sizeof(RitualAtlas))-512;
        if(!fetch(entry().local+end,&wide,sizeof wide)||wide.magic!=TempleViews::Magic||
           wide.bytes>end||wide.bytes>Reserve-assetEnd||(wide.bytes&511)||
           !fetch(entry().local+end-wide.bytes,area+assetEnd,wide.bytes))fault(10);
        for(unsigned j=0;j<Views;j++){
            auto& view=wide.side[j];
            auto& tiles=wide.stone[j];
            if(view.begin>view.end||view.end>wide.bytes||((view.begin|view.end)&3)||
               tiles.start>wide.bytes||tiles.bytes>wide.bytes-tiles.start||
               tiles.count>tiles.bytes/sizeof(Stamp))fault(10);
        }
        landscape+=wide.bytes;
    }
    void resetView(){
        auto& e=entry();
        orientation=~0u;
        pieces=nullptr;materials=nullptr;
        // Graphics precede the first landscape view. Keep the whole set
        // only if all twelve directories still fit after it.
        unsigned peak=0;
        for(auto& sheet:e.view)if(sheet.bytes>peak)peak=sheet.bytes;
        if(hasTurns&&extra.enabled)
            for(auto& s:extra.view)if(s.bytes>peak)peak=s.bytes;
#if defined(FEZ_DSI) || defined(FEZ_TWL_TEST)
        warm.reset(twl::work(),peak);
        if(hasTurns&&extra.enabled)
            warm.arrange([this](unsigned a)->const Sheet&{return sheet(a);});
#endif
        landscape=e.size;
        bool vista=false;
#ifdef FEZ_DS_ISLANDS
        islands=nullptr;islandBytes=0;
        vista=reinterpret_cast<const Local*>(area)->flags&Local::Islands;
#endif
        unsigned first=e.view[0].start;
        unsigned mobile=bufWidth(e.mobileFaces*sizeof(Face))+bufWidth(e.mobilePatterns*sizeof(Pattern));
        // The large shared sprite sheets in the city, village and ZU
        // fit beside the biggest view. Never read a full neon sign
        // from the card on each frame while standing under it.
        if(first>e.size&&first+peak+mobile+128*1024<Reserve&&
           (first-e.size<=448*1024||level==ZuCity||vista)){
            if(!arrive(e.local+e.size,area+e.size,first-e.size,e.size))fault(10);
            landscape=first;
        }
        assetEnd=landscape;
        wide.bytes=0;stone=false;
        if(level==Elders&&(reinterpret_cast<const Local*>(area)->flags&Local::Temple))readTemple();
#ifdef FEZ_DS_ISLANDS
        if(vista)readIslands(first,peak,mobile);
#endif
    }
    __attribute__((noinline)) void loadPieces(){
        auto& e=entry();
#ifdef FEZ_DS_ISLANDS
        if(ahead.target!=~0u&&ahead.target!=level){
            // A transfer cancelled before the switch discards the cache.
            ahead={};orientation=~0u;pieces=nullptr;materials=nullptr;
            landscape=assetEnd+bufWidth(islandBytes)+wide.bytes;
        }
#endif
        if(pieces||!e.mobileFaces)return;
        unsigned nf=e.mobileFaces*sizeof(Face),nt=e.mobilePatterns*sizeof(Pattern);
        if(landscape+bufWidth(nf)+bufWidth(nt)>Reserve)fault(15);
        pieces=reinterpret_cast<Face*>(area+landscape);
        materials=reinterpret_cast<Pattern*>(area+landscape+bufWidth(nf));
        unsigned start=e.local+e.mesh;
        unsigned head=e.view[0].start;
        if(!arrive(start,pieces,nf,head)||!arrive(start+e.faces*sizeof(Face),materials,nt,head+nf))fault(15);
        groups=0;
        for(unsigned j=0;j<e.mobileFaces&&groups<384;){
            auto object=pieces[j].object;
            do{++j;}while(j<e.mobileFaces&&pieces[j].object==object);
            groupEnds[groups++]=j;
        }
        landscape+=bufWidth(nf)+bufWidth(nt);
        orientation=~0u;
    }
#ifdef FEZ_FULL
#pragma GCC pop_options
#endif
    unsigned cached=0,landscape=0,slots=0,ids[256];
    unsigned opaqueRows[256],usedRows[256];
    // Map a stamp to its actual decoded slot. Fixed n%slots used to
    // evict visible neighbours on tall maps and in the pyramid.
    uint8_t tileAt[1024]{};
    unsigned hand=0;
    unsigned limit=Reserve;
    bool scrollReady=false;
    static bool scrollRoom(unsigned id){
        switch(id){
            case AreaMineWrap:case AreaWaterWheel:case AreaWaterWheelB:
            case AreaOrrery:case AreaMausoleum:case AreaLava:return true;
            default:return false;
        }
    }
    bool quarters=false,watching=false;
    const Sprite *geyser=nullptr,*explosion=nullptr;
    unsigned tileSlot(unsigned n){
        if(!slots)return 0;
        if(n>=sizeof tileAt)return n%slots;
        auto& saved=tileAt[n];
        unsigned k=saved;
        if(k<slots&&ids[k]==n)return k;
        k=hand;
        if(++hand==slots)hand=0;
        saved=uint8_t(k);
        return k;
    }
    Tile* pool=nullptr;
    uint8_t* sheetData=nullptr;
    unsigned prefix=0,windowAt=~0u,windowEnd=0;
#if defined(FEZ_DSI) || defined(FEZ_TWL_TEST)
    turns::Staging warm;
    void warmTurn(){
        if(!hasTurns||!extra.enabled||!aligned()||stone)return;
        warm.prepare(orientation,entry().local,[this](unsigned a)->const Sheet&{return sheet(a);},fetch);
    }
#endif
    unsigned poolEnd() const{
        return landscape+cached+(twl::work()?0:slots*sizeof(Tile));
    }
    bool asset(unsigned pos,void* out,unsigned n){
        if(pos>=entry().size&&pos+n<=assetEnd){memcpy(out,area+pos,n);return true;}
        return fetch(entry().local+pos,out,n);
    }
    void orient(unsigned a,bool clean=false){
        if(orientation==a&&clean==stone)return;
        orientation=a;stone=clean;extents=false;
        auto& l=entry();auto& s=stone?wide.stone[a]:sheet(a);
        unsigned space=Reserve-landscape;
        limit=Reserve;scrollReady=false;
        unsigned index=(s.count*sizeof(Stamp)+511)&~511u;
        // A 256 x 192 view intersects up to 9 x 7 grid cells plus
        // dynamic pieces. Prefer a working set to a compressed sheet
        // that leaves room for just a handful of decoded tiles.
        unsigned keep=s.count<88?s.count:88;
        sheetData=nullptr;
        windowAt=~0u;
#if defined(FEZ_DSI) || defined(FEZ_TWL_TEST)
        // A cold diagonal should not force a full large sheet off SD
        // on the input frame. Use the same short window as the DS.
        if(!stone&&hasTurns&&extra.enabled&&
           (aligned()||s.bytes<60*1024||warm.complete(a,s)))
            sheetData=warm.acquire(a,s,l.local,fetch);
#endif
        if(sheetData){
            prefix=s.bytes;
            cached=0;
        }else{
            sheetData=area+landscape;
            prefix=s.bytes+keep*sizeof(Tile)<=space?s.bytes:index;
            cached=prefix;
            // Intermediate views only live for a few frames. On large
            // maps retain the directory and stream visible tile runs.
            // Batch diagonal reads only when all 256 decoded slots still
            // fit. Tight scenes retain the original 8 KiB window.
            constexpr unsigned batch=16*1024;
            unsigned window=index+batch+256*sizeof(Tile)<=space?batch:8192;
            if(!stone&&!aligned()&&s.bytes>=60*1024&&
               index+window+keep*sizeof(Tile)<=space){
                prefix=index;cached=prefix+window;
            }
            if(prefix<index||cached>space)fault(7);
            if(stone){
                if(prefix!=s.bytes)fault(7);
                memcpy(sheetData,wideData()+s.start,prefix);
            }else if(!fetch(l.local+s.start,sheetData,prefix))fault(7);
        }
        constexpr unsigned panBytes=bufWidth(sizeof(ScrollLayer));
        if(!stone&&scrollRoom(level)&&aligned()&&
           cached+panBytes+96*sizeof(Tile)<=space){
            space-=panBytes;limit-=panBytes;
        }
        pool=reinterpret_cast<Tile*>(area+landscape+cached);
        slots=(space-cached)/sizeof(Tile);
        if(slots>256)slots=256;
        if(slots>s.count)slots=s.count;
        if(quarters&&aligned()&&slots>112)slots=112;
        // The extra pool is idle while in glasses. resetView() always
        // invalidates its slot IDs on the way back to the side view.
        if(auto work=twl::work()){
            static_assert(256*sizeof(Tile)<=twl::WorkBytes);
            pool=reinterpret_cast<Tile*>(work);
            slots=s.count<256?s.count:256;
        }
        hand=0;
        memset(ids,255,sizeof ids);
    }
    Stamp* tiles(){return reinterpret_cast<Stamp*>(sheetData);}
    // The pyramid's collision data leaves room only for its tile directory.
    // Fetch individual visible blocks on demand if the sheet does not fit.
    static constexpr int NoClip=65536;
    const uint8_t* compressed(const Stamp& t,uint8_t (&extra)[sizeof(Tile)+64],int x=NoClip,int y=0){
        if(t.offset<=prefix&&t.bytes<=prefix-t.offset)return sheetData+t.offset;
        const auto& s=sheet(orientation);
        if(t.bytes>sizeof extra||t.offset>s.bytes||t.bytes>s.bytes-t.offset)fault(8);
        if(cached>prefix){
            unsigned capacity=cached-prefix;
            if(t.offset<windowAt||t.offset+t.bytes>windowEnd){
                windowAt=t.offset&~511u;
                unsigned n=s.bytes-windowAt;
                if(n>capacity)n=capacity;
                windowEnd=windowAt+n;
                // Only static stamps have final screen coordinates. Trim
                // unused trailing sectors, never the requested tile. A new
                // camera position can fetch the tail on a later miss.
                if(!t.object&&x!=NoClip){
                    unsigned last=t.offset+t.bytes;
                    for(auto p=&t+1;p<tiles()+s.count&&p->offset<windowEnd;++p){
                        if(p->offset>last+4096)break;
                        if(p->object){last=windowEnd;break;}
                        if(unsigned(p->x-x+31)<287&&unsigned(p->y-y+31)<223)last=p->offset+p->bytes;
                    }
                    last=(last+511)&~511u;
                    if(last<windowEnd)windowEnd=last;
                }
                if(!fetch(entry().local+s.start+windowAt,sheetData+prefix,windowEnd-windowAt))fault(8);
            }
            return sheetData+prefix+(t.offset-windowAt);
        }
        if(!fetch(entry().local+s.start+t.offset,extra,t.bytes))fault(8);
        return extra;
    }
};
inline WorldBank bank;
#ifdef FEZ_REFERENCE_FLOW
// A test of reloading a save can have two independent copies of a room.
// Only the live game borrows the cartridge bank.
inline Room* primary=nullptr;
#endif
// Preserve the starting position of all four hands on old play-time
// saves. On later boots the stored origin also covers time powered off.
struct TowerClock {
    unsigned sample=0;
    void sync(Game& g,unsigned stamp){
        unsigned elapsed=unsigned(g.playTime);
        if(stamp<DS_CLOCK_BASE||stamp<=elapsed||stamp<g.history.created){
            if(!sample)g.replayEpoch=g.history.created?g.history.created:1;
            return;
        }
        if(stamp==sample)return;
        if(g.history.created<DS_CLOCK_BASE){
            g.history.created=stamp-elapsed;
            g.change();
        }
        unsigned origin=stamp-elapsed;
        if(!sample||origin>g.replayEpoch+2||g.replayEpoch>origin+2)g.replayEpoch=origin;
        sample=stamp;
    }
};
}
namespace fez {
Room& ensureActive(Room& r){
#ifdef FEZ_REFERENCE_FLOW
    if(campaign::primary && &campaign::primary[r.info.location]!=&r)return r;
#endif
    if(campaign::bank.level!=r.info.location)campaign::bank.load(r);
    return r;
}
#ifndef FEZ_REFERENCE_FLOW
bool Flow::advance(Game&,Input,float){return screen==Screen::Credits;}
void Flow::reboot(Game& g){
#ifdef FEZ_FULL
    campaign::pendingIntro=(g.location==AreaTempleOfLove||(g.location==AreaHexRebuild&&g.ending.count==64))?2:1;
#endif
    if(g.location==AreaHexRebuild){
        g.location=g.ending.count==64?AreaGomezHouseEnd64:AreaGomezHouseEnd32;
        g.entry=0;g.reset();
    }else g.resume(g.location==AreaTempleOfLove);
    screen=Screen::Play;
}
void Flow::finish(Game& g){
    g.history.global|=WorldHistory::CanPlus|(g.doorCubes()>=64?WorldHistory::Finished64:WorldHistory::Finished32);
    g.change();screen=Screen::Credits;
}
#endif
}
