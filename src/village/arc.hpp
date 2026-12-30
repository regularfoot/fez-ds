#pragma once
#include "arc_data.hpp"
#include "cartridge.hpp"
#ifdef FEZ_DSI
#include "arc_dsi.hpp"
#endif

namespace village::arc {
struct Stream {
    Directory book;
    unsigned active=0,location=~0u;
    Phase phase{};
#ifdef FEZ_DSI
    TwlPages pages;
    static bool readPage(unsigned at,void* out,unsigned span,bool ahead){
        unsigned address=bank().pos+at;
        return ahead?card::stageTurn(address,out,span):card::bulkRead(address,out,span);
    }
#else
    static constexpr unsigned Slots=1;
    unsigned keys[Slots]{},borrowed=0;
#endif
    static FileRange bank(){return cartridge[8];}
    void begin(){
        auto f=bank();
        if(f.bytes<Header||!card::read(f.pos,&book,Header)||book.signature!=Signature)return;
        active=1;
    }
#ifndef FEZ_DSI
    // The full first-person atlas is cold during a side view. Borrow only
    // whole sectors contained by its three consecutive compressed blocks.
    // The tower has enough space after its own, smaller bank.
    uint8_t* storage(const Travel& game){
        auto base=reinterpret_cast<uint8_t*>(&world_data);
        if(game.tower()){
            borrowed=0;
            unsigned begin=sectors(cartridge[1].bytes);
            return begin+Page<=unsigned(world_end-base)?base+begin:nullptr;
        }
        const auto& scene=game.pack.scenes[0];
        unsigned begin=sectors(scene.bitmap.src);
        unsigned end=scene.palettes.src+scene.palettes.packed;
        if(begin<sizeof(Pack)||end>cartridge[7].bytes||begin+Page>end)return nullptr;
        borrowed=begin;
        return base+begin;
    }
    bool restore(const Travel& game){
        if(!borrowed||game.tower()||game.prologue())return true;
        keys[0]=0;
        auto out=reinterpret_cast<uint8_t*>(&world_data)+borrowed;
        if(!card::bulkRead(cartridge[7].pos+borrowed,out,Page))return false;
        borrowed=0;
        return true;
    }
#else
    bool restore(const Travel&)const{return true;}
#endif
    static int band(const Travel& g){
        return g.viewBand();
    }
    const Pack* get(const Travel& game,unsigned index,int b){
#ifdef FEZ_DSI
        (void)game;(void)b;
        return pages.access(book,bank().bytes,index,false,readPage);
#else
        if(index>=Count)return nullptr;
        unsigned n=bytes(book,index),src=book.sector[index]*512u;
        auto f=bank();
        if(n<sizeof(Slice)||n>Page-sizeof(Pack)||src<Header||src>f.bytes||n>f.bytes-src)return nullptr;
        auto dst=storage(game);
        if(!dst)return nullptr;
        auto p=reinterpret_cast<Pack*>(dst);
        if(keys[0]==index+1)return p;
        keys[0]=0;
        auto data=dst+sizeof(Pack);
        if(!card::bulkRead(f.pos+src,data,n))return nullptr;
        reinterpret_cast<const Slice*>(data)->bind(*p,b);
        keys[0]=index+1;
        return p;
#endif
    }
    void select(Travel& game){
        game.extraView=nullptr;game.extraPose=-1;
        if(location!=game.pack.info.location){
            location=game.pack.info.location;
#ifndef FEZ_DSI
            keys[0]=borrowed=0;
#endif
            phase.tick=-1;
        }
        if(!active||!game.direction||game.prologue()||game.wakingRoom()){phase.tick=-1;return;}
        int view=phase.sample(book,game.outside,game.room().side,game.direction,game.turnTick);
        game.extraPose=view;
        if(!(view&1))return;
        int b=band(game);
        auto index=pageNumber(game.outside,game.tower(),game.visit,view,b);
        game.extraView=get(game,index,b);
        if(!game.extraView)game.extraPose=-1;
    }
#ifdef FEZ_DSI
    void prepare(const Travel& game){
        if(!active||!pages.mem||game.direction||game.prologue()||game.wakingRoom()||
           game.look.active||game.door()||game.scene!=Travel::Free||
           (!game.outside&&unsigned(game.visit)>=Homes))return;
        pages.schedule(game.outside,game.tower(),game.visit,game.room().side,game.viewTop());
        pages.prepare(book,bank().bytes,readPage);
    }
#endif
};
}
