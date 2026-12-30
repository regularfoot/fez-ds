#pragma once
#include "mailbox.h"
#include "wake_trace.h"
#include "extra.hpp"
namespace village {
namespace card {
inline unsigned medium(){
    for(unsigned n=160000000;n;--n){
        unsigned state=STORAGE->ready;
        if(state==DS_READY||state==DS_SLOT||state==DS_FAILED)return state;
    }
    return DS_FAILED;
}
#ifdef FEZ_DSI
static_assert(twl::IndexAddress+sizeof(twl::RomCache::Index)<=TurnAddress);
static_assert(TurnAddress+TurnBytes<=twl::WorkAddress);
inline bool stageTurn(unsigned pos,void* destination,unsigned n){
    if(!twl::expanded())return false;
    return twl::requestTurn(*TURN_REQUEST,pos,n,[&](){
        // ARM7 never touches the destination. Invalidate only the
        // read-only staging page, then copy into its current owner.
        for(unsigned addr=TurnAddress;addr<TurnAddress+n;addr+=32)
            asm volatile("mcr p15, 0, %0, c7, c6, 1"::"r"(addr):"memory");
        memcpy(destination,TURN_PAGE,n);
    });
}
#endif
#ifdef FEZ_WAKE_DIAG
__attribute__((noinline,noclone,optimize("Os")))
#endif
inline bool request(unsigned command,unsigned address,void *ptr,unsigned bytes){
    unsigned limit=160000000;
    if(medium()!=DS_READY)return false;
    while(STORAGE->command){
#ifdef FEZ_WAKE_DIAG
        if(limit==159800000)WAKE9(0,command);
#endif
        if(!--limit){WAKE9(0,94);return false;}
    }
    STORAGE->offset=address;
    STORAGE->buffer=reinterpret_cast<unsigned>(ptr);
    STORAGE->length=bytes;
    asm volatile("mcr p15, 0, %0, c7, c10, 4"::"r"(0):"memory");
    STORAGE->command=command;
    while(STORAGE->command){
#ifdef FEZ_WAKE_DIAG
        if(limit==159800000)WAKE9(0,command);
#endif
        if(!--limit){WAKE9(0,94);return false;}
    }
    // The SD service writes directly into ARM9 RAM. No dirty lines exist
    // in the write-through region, including partially filled edge lines.
    unsigned at=reinterpret_cast<unsigned>(ptr);
    if(command!=DS_SAVE&&command!=DS_LANG_WRITE&&command!=DS_ZOOM_WRITE&&(at<0x023e0000||at>=twl::WorkAddress)){
        asm volatile("mcr p15, 0, %0, c7, c6, 0"::"r"(0):"memory");
        if(reinterpret_cast<unsigned>(ptr)==0x02040000)
            asm volatile("mcr p15, 0, %0, c7, c5, 0"::"r"(0):"memory");
    }
    return STORAGE->success!=0;
}
#ifdef FEZ_DSI
inline bool read(unsigned address,void *dst,unsigned bytes){
#if defined(FEZ_FULL) && !defined(FEZ_LAUNCHER)
    // Keep streams, ARM7 sample buffers, save records and executable
    // overlays out of the texture cache. Only the places bank is hot.
    auto ranges=reinterpret_cast<volatile unsigned*>(0x023e4100);
    unsigned start=ranges[8],size=ranges[9],at=address-start;
    if(at<size&&bytes<=size-at){
        return twl::cache().read(address,dst,bytes,[](unsigned pos,void* out,unsigned n){
            return request(DS_ROM,pos,out,n);
        });
    }
#endif
    return request(DS_ROM,address,dst,bytes);
}
#endif
}
struct SdEeprom {
    void begin(){}
    unsigned preference(bool zoom=false){
        unsigned word=0;
        return card::request(zoom?DS_ZOOM_READ:DS_LANG_READ,0,&word,2)?word:0;
    }
    bool remember(unsigned code,bool zoom=false){
        return card::request(zoom?DS_ZOOM_WRITE:DS_LANG_WRITE,0,&code,2)&&preference(zoom)==code;
    }
    bool read(unsigned slot,void *buf,unsigned n){
        return card::request(DS_LOAD,8192*profile()+1024+256*slot,buf,n);
    }
    bool write(unsigned slot,const void *buf,unsigned n){
        return card::request(DS_SAVE,8192*profile()+1024+256*slot,const_cast<void*>(buf),n);
    }
};
#ifdef FEZ_DSI
using Eeprom=SdEeprom;
#endif
}
