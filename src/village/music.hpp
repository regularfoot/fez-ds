#pragma once
#include "music_pages.hpp"
#include "cartridge.hpp"
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
#include "../dsi/perf.h"
#endif

namespace village {
inline volatile unsigned& musicLevel(){return *reinterpret_cast<volatile unsigned*>(0x023e416c);}
struct Music : MusicStream {
    static inline Music* active=nullptr;
    static bool reset(){
        MUSIC_IPC->command=MusicReset;
        for(unsigned j=0;j<800000;j++)if(!MUSIC_IPC->command)return true;
        return false;
    }
    void start(){
        auto r=cartridge[6];
        if(!reset()||r.bytes<8192||!card::read(r.pos,MUSIC_DIR,8192))return;
        auto d=reinterpret_cast<const Directory*>(MUSIC_DIR);
        if(d->magic==0x314d5a46&&d->count<=320&&d->tracks<256){dir=d;active=this;}
    }
    // A track change fades out on ARM7 while the old stream is still fed.
    __attribute__((noinline)) void stream(unsigned id,unsigned level,unsigned upcoming=0){
        if(!dir||id>dir->tracks)return;
        auto m=MUSIC_IPC;
        if(current!=id){
            m->target=0;
            if(!m->gain){
                if(id&&!valid(id,cartridge[6].bytes))return;
                cursor=id?resume(id,m->sent-m->pulled+7):0;
                if(!reset()){dir=nullptr;return;}
                current=id;
            }
        }
        if(current==id){
            m->target=id?level*musicLevel()/10:0;
            if(upcoming&&shared(upcoming))upcoming=0;
        }else upcoming=id;
        unsigned pages=startupReads(m->sent);
        feed(upcoming);
        while(--pages)feed();
    }
    __attribute__((noinline)) void feed(unsigned upcoming=0){
        if(!dir)return;
        auto m=MUSIC_IPC;
        const auto& file=cartridge[6];
        unsigned sent=m->sent,pulled=m->pulled;
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
        unsigned begin=IO16(0x0400010c);
        bool readNow=false,ended=current&&cursor==dir->track[current].blocks;
#endif
#if defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)
        auto job=MUSIC_REQUEST;
        unsigned state=job->state;
        if(state==MusicReady||state==MusicFailed){
            // A completed page left by the menu has no live reservation.
            asm volatile("":::"memory");
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
            if(pages.pending){
                ++delivery.completed;
                if(state==MusicFailed)++delivery.failed;
                if(job->ticks>delivery.worstRead)delivery.worstRead=job->ticks;
            }
#endif
            pages.publish(state==MusicReady,MUSIC_PAGE,current,cursor);
            asm volatile("":::"memory");
            job->state=MusicIdle;
        }
#endif
        auto read=[&](unsigned id,unsigned pos,unsigned count,void* out,bool ahead)->int{
            (void)ahead;
            const auto& t=dir->track[id];
            bool ok=valid(id,file.bytes)&&pos<t.blocks&&count<=t.blocks-pos;
            unsigned offset=file.pos+t.offset+pos*512;
#if defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)
            // On a DSi running the DS build the SD reader is also on
            // ARM7. Never block a doorway frame just to prefetch music.
            if(ahead&&ok&&!pages.backgroundFailed&&STORAGE->ready==DS_READY){
                if(job->state!=MusicIdle)return MusicPages::Busy;
                job->offset=offset;job->bytes=count*512;
                asm volatile("mcr p15, 0, %0, c7, c10, 4"::"r"(0):"memory");
                job->state=MusicReading;
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
                ++delivery.prefetch;
#endif
                return MusicPages::Queued;
            }
#endif
            if(ok)ok=card::read(offset,out,count*512);
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
            readNow=true;
            if(ahead)++delivery.prefetch;else ++delivery.demand;
            if(!ok)++delivery.errors;
#endif
            return ok;
        };
        int n=refill(sent,pulled,MUSIC_FIFO,upcoming,musicLevel()!=0,read);
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
        if(n>0){
            delivery.blocks+=unsigned(n);
            if(!readNow&&!ended)delivery.hits+=unsigned(n);
        }
        if(readNow||n>0){
            unsigned dt=(IO16(0x0400010c)-begin)&65535;
            if(dt>delivery.worst)delivery.worst=dt;
        }
#endif
        if(n<0){m->target=0;dir=nullptr;return;}
        if(!n)return;
        asm volatile("":::"memory");
        m->sent=sent+unsigned(n);
    }
    void title(){if(dir)stream(dir->title,84);}
    // The title and runtime use zero-based rules. A transition hint is
    // one-based so zero still means that there is no known destination.
    void scene(unsigned plan,unsigned hour,int y,unsigned level,unsigned hint=0){
        if(!dir||plan>=dir->count)return;
        auto id=trackFor(plan,hour,y);
        if(dir->track[id].flags&2)level=level*3/5;
        stream(id,level,hint?trackFor(hint-1,hour,y):0);
    }
};
inline void card::feedMusic(){if(Music::active)Music::active->feed();}
}
