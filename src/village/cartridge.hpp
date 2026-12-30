#pragma once
#include "layout.hpp"
#include "slots.hpp"
#if defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)
#include "../dsi/port.hpp"
#endif
namespace village {
struct FileRange { unsigned pos,bytes; };
#ifdef FEZ_LAUNCHER
extern "C" const FileRange cartridge[9];
#elif defined(FEZ_FULL)
extern "C" const FileRange cartridge[7];
#else
extern "C" const FileRange cartridge[3];
#endif
extern "C" Pack world_data;
extern "C" unsigned char world_end[];
namespace card {
#ifndef FEZ_DSI
#ifdef FEZ_DS_MEDIA
constexpr unsigned ProgramOffset=0x4000;
inline bool onSD(){return medium()!=DS_SLOT;}
#else
constexpr unsigned ProgramOffset=512;
#endif
inline void claim(){IO16(0x04000204)&=~0x800;}
inline bool read(unsigned address,void* dst,unsigned bytes) {
#ifdef FEZ_DS_MEDIA
    if(onSD())return request(DS_ROM,address,dst,bytes);
#endif
    claim();
    auto out=static_cast<unsigned*>(dst);
    IO16(0x040001a0)=0x8000;
    for(unsigned j=0;j<bytes;j+=512,address+=512){
        IO8(0x040001a8)=0xb7;
        IO8(0x040001a9)=address>>24;IO8(0x040001aa)=address>>16;
        IO8(0x040001ab)=address>>8;IO8(0x040001ac)=address;
        IO8(0x040001ad)=0;IO8(0x040001ae)=0;IO8(0x040001af)=0;
        IO32(0x040001a4)=0xa1000000;
        int n=0,limit=80000;
        while(IO32(0x040001a4)&0x80000000u){
            if(!--limit)return false;
            if(IO32(0x040001a4)&0x800000u){
                if(n>=128)return false;
                *out++=IO32(0x04100010);++n;
            }
        }
        if(n!=128)return false;
    }
    IO16(0x040001a0)=0;
#ifdef FEZ_DS_MEDIA
    if(reinterpret_cast<unsigned>(dst)==0x02040000){
        asm volatile("mcr p15, 0, %0, c7, c10, 4"::"r"(0):"memory");
        asm volatile("mcr p15, 0, %0, c7, c5, 0"::"r"(0):"memory");
    }
#endif
    return true;
}
#else
constexpr unsigned ProgramOffset=0x4000;
#endif
#ifdef FEZ_FULL
inline void feedMusic();
// Even a large room load must leave time for the ARM7 to service the PCM ring.
inline bool bulkRead(unsigned address,void* dst,unsigned bytes){
    auto p=static_cast<uint8_t*>(dst);
    constexpr unsigned batch=65536;
    while(bytes>batch){
        if(!read(address,p,batch))return false;
        address+=batch;p+=batch;bytes-=batch;
        feedMusic();
    }
    return read(address,p,bytes);
}
#else
inline bool bulkRead(unsigned address,void* dst,unsigned bytes){return read(address,dst,bytes);}
#endif
inline bool load(unsigned scene) {
    unsigned base=reinterpret_cast<unsigned>(&world_data);
    unsigned capacity=reinterpret_cast<unsigned>(world_end)-base;
#ifdef FEZ_LAUNCHER
    FileRange range=cartridge[scene==World?7:scene==Village?0:1];
#else
    FileRange range=scene==World?FileRange{base-0x02000000+ProgramOffset,capacity}:cartridge[scene==Village?0:1];
#endif
    if(range.bytes>capacity||!range.bytes||range.pos%512)return false;
    IO16(0x0400006c)=0x8010;
    for(int tries=0;tries<2;tries++)
        if(bulkRead(range.pos,&world_data,range.bytes)&&world_data.info.location==scene)return true;
    return false;
}
}
}

namespace village {
#ifndef FEZ_DSI
// Slot-1 EEPROM, two-byte addressing. Separate pages for alternating saves.
// No FAT or access to the console's firmware settings.
struct SlotEeprom {
    bool ok=true;
    uint8_t send(unsigned byte,bool hold=true){
        IO16(0x040001a0)=hold?0xa040:0xa000;
        IO8(0x040001a2)=byte;
        unsigned limit=8000;
        while(IO16(0x040001a0)&128)if(!--limit){ok=false;break;}
        auto result=IO8(0x040001a2);
        if(!hold)IO16(0x040001a0)=0;
        return result;
    }
    void address(unsigned op,unsigned pos){
        send(op);send(pos>>8);send(pos);
    }
    void begin(){
        card::claim();
        address(3,1024);send(0,false);
    }
    bool read(unsigned slot,void* out,unsigned n){
        if(!ok)return false;
#ifdef FEZ_FULL
        unsigned id=profile();
        if(id>=3||slot>=26)return false;
        unsigned cap=SlotLayout::capacity(id,slot);
        if(n>cap){
            if(slot<2||n!=3072||!cap)return false;
            memset(static_cast<uint8_t*>(out)+cap,0,n-cap);
            n=cap;
        }
        address(3,SlotLayout::offset(id,slot));
#else
        address(3,1024+256*slot);
#endif
        for(unsigned j=0;j<n;j++)static_cast<uint8_t*>(out)[j]=send(0,j+1<n);
        return ok;
    }
#ifdef FEZ_FULL
    // Last page of the unused 1 KiB prefix. The three save journals
    // start at byte 1024. Protect a foreign prefix from modification.
    static constexpr unsigned TagAt=992;
    static constexpr unsigned tagId(bool zoom){return zoom?0x314d4f5a:0x31474e4c;} // ZOM1 / LNG1
    struct Preference {uint32_t tag;uint16_t code,inverse;};
    static_assert(TagAt+2*sizeof(Preference)<=1024);
    bool tag(Preference& out,bool zoom){
        address(3,TagAt+zoom*sizeof out);
        auto dst=reinterpret_cast<uint8_t*>(&out);
        for(unsigned j=0;j<sizeof out;++j)dst[j]=send(0,j+1<sizeof out);
        return ok;
    }
    unsigned preference(bool zoom=false){
        Preference p;
        return tag(p,zoom)&&p.tag==tagId(zoom)&&(p.code^p.inverse)==65535?p.code:0;
    }
    bool remember(unsigned code,bool zoom=false){
        Preference old;
        if(!tag(old,zoom))return false;
        if(old.tag!=tagId(zoom)){
            auto p=reinterpret_cast<uint8_t*>(&old);
            for(unsigned j=0;j<sizeof old;++j)if(p[j]!=0xff&&p[j]!=0)return false;
        }
        Preference p{tagId(zoom),uint16_t(code),uint16_t(~code)};
        return program(TagAt+zoom*sizeof p,reinterpret_cast<const uint8_t*>(&p),sizeof p)&&preference(zoom)==code;
    }
#endif
    bool program(unsigned pos,const uint8_t* data,unsigned n){
        send(6,false);address(2,pos);
        for(unsigned j=0;j<n;j++)send(data[j],j+1<n);
        unsigned limit=2048;
        do {
            send(5);
            if(!(send(0,false)&1))break;
            if(!--limit||!ok)return false;
        }while(true);
        return ok;
    }
    bool write(unsigned slot,const void* ptr,unsigned n){
        if(!ok||n%32||n>256)return false;
#ifdef FEZ_FULL
        unsigned id=profile();
        if(id>=3||slot>=26||n>SlotLayout::capacity(id,slot))return false;
        unsigned pos=SlotLayout::offset(id,slot);
#else
        unsigned pos=1024+256*slot;
#endif
        const auto* data=static_cast<const uint8_t*>(ptr);
        for(unsigned off=0;off<n;off+=32)if(!program(pos+off,data+off,32))return false;
        return ok;
    }
};
#ifdef FEZ_DS_MEDIA
// DS and DS Lite keep the cartridge layout. The same binary on a TWL
// SD uses the file service, with journals distinct from the DSi edition.
struct Eeprom : SlotEeprom {
    void begin(){if(!card::onSD())SlotEeprom::begin();}
    unsigned preference(bool zoom=false){
        return card::onSD()?SdEeprom{}.preference(zoom):SlotEeprom::preference(zoom);
    }
    bool remember(unsigned code,bool zoom=false){
        return card::onSD()?SdEeprom{}.remember(code,zoom):SlotEeprom::remember(code,zoom);
    }
    bool read(unsigned slot,void* out,unsigned n){
        return card::onSD()?SdEeprom{}.read(slot,out,n):SlotEeprom::read(slot,out,n);
    }
    bool write(unsigned slot,const void* ptr,unsigned n){
        return card::onSD()?SdEeprom{}.write(slot,ptr,n):SlotEeprom::write(slot,ptr,n);
    }
};
#else
using Eeprom=SlotEeprom;
#endif
#endif
}
