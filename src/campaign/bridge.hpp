#pragma once
#include <stdint.h>
#include <string.h>
#include "room.hpp"
namespace campaign {
constexpr unsigned Entry=0x02040000,JournalId=0x32435a46;
inline unsigned journalSum(unsigned serial,const uint8_t* bytes,unsigned size){
    unsigned a=1,b=0;
    auto add=[&](unsigned x){a=(a+x)%65521;b=(b+a)%65521;};
    for(int i=0;i<4;i++)add(uint8_t(serial>>(8*i)));
    for(unsigned i=0;i<size;i++)add(bytes[i]);
    return a|(b<<16);
}
// A zero-run stream keeps the original fixed-layout level history while
// fitting two independent generations in a two-byte-address EEPROM.
struct Record {
    unsigned id,serial,size,sum;
    uint8_t bytes[3056];
    unsigned checksum()const{
        return journalSum(serial,bytes,size);
    }
    bool encode(const fez::Save& s,unsigned generation){
        auto src=reinterpret_cast<const uint8_t*>(&s);
        id=JournalId;serial=generation;size=0;
        for(unsigned j=0;j<sizeof s;){
            unsigned n=1;
            bool zero=src[j]==0;
            while(j+n<sizeof s&&n<128&&bool(!src[j+n])==zero)++n;
            if(size+1+(zero?0:n)>sizeof bytes)return false;
            bytes[size++]=uint8_t(n-1)|(zero?128:0);
            if(!zero){memcpy(bytes+size,src+j,n);size+=n;}
            j+=n;
        }
        sum=checksum();return true;
    }
    bool unpack(fez::Save& s)const{
        if(id!=JournalId||!size||size>sizeof bytes||sum!=checksum())return false;
        auto dst=reinterpret_cast<uint8_t*>(&s);unsigned written=0;
        for(unsigned j=0;j<size;){
            unsigned header=bytes[j++],n=(header&127)+1;
            if(written+n>sizeof s)return false;
            if(header&128)memset(dst+written,0,n);
            else{if(j+n>size)return false;memcpy(dst+written,bytes+j,n);j+=n;}
            written+=n;
        }
        return written==sizeof s&&s.used();
    }
    bool read(fez::Save& s)const{
        return unpack(s)&&s.valid();
    }
};
static_assert(sizeof(Record)==3072);
enum MenuEntry : unsigned { Cold, PauseMenu, EndCredits, SaveFailure, PickSlot, BackToTitle, FirstHome };
struct Transfer {
    unsigned visited,unlocked,key,collected,towerBits,chests,solved,anti,paper,sun;
    unsigned plus=0;
    void (*returnMenu)(MenuEntry)=nullptr;
    bool ceremony=false;
    unsigned side=0;
    fez::Vec3 position{};
    unsigned ticks=0;
    float skyHeight=0;
};
static_assert(sizeof(Transfer)<=256);
inline Transfer& transfer(){return *reinterpret_cast<Transfer*>(0x023e4200);}
}
#ifdef FEZ_LAUNCHER
namespace village {
extern "C" [[noreturn]] void returnMenu(campaign::MenuEntry);
inline void launch(Travel& g,bool plus=false,bool ceremony=false){
    auto f=cartridge[3];
    if(f.bytes>512*1024||!f.bytes){g.mediaError=true;return;}
    campaign::transfer()={g.visited,g.unlocked,g.looseKey,g.collected,g.towerBits,g.chests,
        g.solved,g.anti,g.hasMap,g.sun,unsigned(plus),returnMenu,ceremony,unsigned(g.world.side),g.player.pos,g.clock,g.followPos.y};
    memcpy(reinterpret_cast<void*>(0x023e4100),cartridge,7*sizeof(FileRange));
    if(!ceremony)IO16(0x0400006c)=0x8010;
    for(int i=0;i<6;i++)Sound::send(i,0,1);
    Music::reset();
    if(card::read(f.pos,reinterpret_cast<void*>(campaign::Entry),f.bytes))
        reinterpret_cast<void(*)()>(campaign::Entry)();
    g.mediaError=true;
}
}
#endif
