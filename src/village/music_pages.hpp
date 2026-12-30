#pragma once
#include "music.h"
#include <stdint.h>
#include <string.h>

namespace village {
// The DS plays one pre-mixed stream. A page is the same four sectors
// as one normal ARM9 refill. Reading ahead never advances playback.
struct MusicPages {
    static constexpr unsigned Blocks=4,Sector=512;
    struct Page {
        unsigned track=0,first=0,count=0;
        uint32_t data[Blocks*Sector/4];
        bool has(unsigned id,unsigned pos,unsigned n)const{
            return count&&track==id&&pos>=first&&pos-first<count&&n<=count-(pos-first);
        }
    };
    Page stream,destination;
    enum Result { Error,Complete,Queued,Busy };
    unsigned pending=0,delay=0,quiet=0;
    bool arriving=false,disabled=false,backgroundFailed=false;
    // The reserved tag remains invisible until the SD service publishes
    // a whole page. A late read cannot replace a newer demand refill.
    bool publish(bool ok,const uint8_t* bytes,unsigned current,unsigned cursor){
        if(!pending)return false;
        auto& p=arriving?destination:stream;
        bool useful=ok&&(p.track==current?p.first==cursor:arriving);
        if(useful){
            memcpy(p.data,bytes,pending*Sector);
            p.count=pending;
            delay=0;
        }else if(ok&&p.track==current){
            // A card slower than the playback deadline would issue the
            // same traffic twice. Back off in units of actual refills.
            delay=!delay?8:delay<256?2*delay:256;
            quiet=delay;
        }
        pending=0;
        // On a failed second cursor the normal ROM handle can still
        // read ahead. Stop speculation only if that handle fails too.
        if(!ok)backgroundFailed=true;
        return useful;
    }
    template<class Read>
    bool warm(Page& p,unsigned id,unsigned pos,unsigned blocks,Read& read){
        if(disabled||pending||!id||pos>=blocks||p.has(id,pos,1))return false;
        unsigned n=blocks-pos;
        if(n>Blocks)n=Blocks;
        // A failed or partial read cannot leave a valid old tag.
        p.count=0;
        int result=read(id,pos,n,p.data);
        if(result==Error){disabled=true;return false;}
        if(result==Busy)return false;
        p.track=id;p.first=pos;
        if(result==Queued){arriving=&p==&destination;pending=n;}
        else p.count=n;
        return true;
    }
    bool take(unsigned id,unsigned pos,unsigned count,void* out){
        auto& p=stream.has(id,pos,count)?stream:destination;
        if(!p.has(id,pos,count))return false;
        memcpy(out,p.data+(pos-p.first)*(Sector/4),count*Sector);
        p.count=0;
        return true;
    }
};

struct MusicIndex {
    struct Track {unsigned offset;uint16_t blocks;uint8_t song,flags;};
    struct Directory {
        unsigned magic;
        uint16_t count,tracks;
        uint8_t reserved,title,solo,pad[5];
        uint8_t rules[320][4][4];
        uint8_t zones[320][3];
        Track track[256];
    };
    static_assert(sizeof(Directory)<=8192);
    const Directory* dir=nullptr;
    unsigned current=0,cursor=0;
    bool valid(unsigned id,unsigned bytes)const{
        if(!dir||!id||id>dir->tracks)return false;
        const auto& t=dir->track[id];
        return t.blocks&&t.offset>=8192&&!(t.offset%512)&&t.offset<=bytes&&
               t.blocks*512u<=bytes-t.offset;
    }
    unsigned trackFor(unsigned plan,unsigned hour,int y)const{
        if(!dir||plan>=dir->count)return 0;
        unsigned phase=hour>=21||hour<2?3:hour<5?0:hour<19?1:2;
        unsigned zone=0;
        while(zone<3&&y>=dir->zones[plan][zone])zone++;
        return dir->rules[plan][zone][phase];
    }
    bool shared(unsigned id)const{
        // An anticipated track can reach resume() before the normal
        // stream validity check. Never wrap a cursor modulo an empty mix.
        return dir&&id&&id<=dir->tracks&&current&&current<=dir->tracks&&
               dir->track[id].blocks&&dir->track[current].blocks&&dir->track[id].song&&
               dir->track[id].song==dir->track[current].song;
    }
    // Related mixes use a common clock, excluding the outstanding
    // compressed sectors and the seven decoded sectors in the PCM ring.
    unsigned resume(unsigned id,unsigned ahead)const{
        if(!shared(id))return 0;
        unsigned blocks=dir->track[current].blocks;
        return ((cursor+blocks-ahead%blocks)%blocks)%dir->track[id].blocks;
    }
};
// Host tests use the same path with an in-memory sector reader. A cache
// miss is always recoverable through the normal synchronous refill.
struct MusicStream : MusicIndex {
    MusicPages pages;
    // The first scene redraw can take longer than four sectors of PCM.
    // Start with two full pages, including when a shared mix resumes a
    // few sectors before its loop. Normal updates still take one page.
    unsigned startupReads(unsigned sent)const{
        static_assert(3*MusicPages::Blocks<=MusicBlocks);
        if(sent||!current||!dir||current>dir->tracks)return 1;
        unsigned rest=dir->track[current].blocks-cursor;
        return rest&&rest<MusicPages::Blocks?3:2;
    }
    template<class Read>
    int refill(unsigned sent,unsigned pulled,uint8_t* fifo,unsigned upcoming,
               bool allow,Read read){
        static_assert(MusicBlocks%MusicPages::Blocks==0);
        unsigned left=sent-pulled;
        if(!dir||left>MusicBlocks||current>dir->tracks)return -1;
        if(current&&left<=MusicBlocks-MusicPages::Blocks){
            const auto& t=dir->track[current];
            if(!t.blocks||cursor>t.blocks)return -1;
            unsigned index=sent%MusicBlocks,n=MusicBlocks-index;
            if(n>MusicPages::Blocks)n=MusicPages::Blocks;
            auto out=fifo+index*512;
            if(cursor==t.blocks){
                // A one-shot ends in silence. Never replay it during a long wait.
                memset(out,0,n*512);
            }else{
                if(n>t.blocks-cursor)n=t.blocks-cursor;
                if(!pages.take(current,cursor,n,out)&&!read(current,cursor,n,out,false))return -1;
                cursor+=n;
                if(cursor==t.blocks&&!(t.flags&1))cursor=0;
            }
            if(pages.quiet)--pages.quiet;
            return int(n);
        }
        if(!allow||pages.disabled||pages.pending||pages.quiet)return 0;
        // Only one speculative transfer per turn, with priority for the
        // next refill of the playing stream, including its loop boundary.
        auto load=[&](unsigned id,unsigned pos,unsigned count,void* out){
            return read(id,pos,count,out,true);
        };
        if(current){
            auto& t=dir->track[current];
            auto& target=pages.destination;
            if(cursor<t.blocks&&!pages.stream.has(current,cursor,1)&&!target.has(current,cursor,1)){
                unsigned end=cursor+MusicBlocks-sent%MusicBlocks;
                pages.warm(pages.stream,current,cursor,end<t.blocks?end:t.blocks,load);
                return 0;
            }
            // The final page can be one sector long. Queue the restart
            // before decoding it, without replaying a one-shot ending.
            if(!(t.flags&1)&&cursor+MusicPages::Blocks>=t.blocks&&cursor&&
               !target.has(current,0,1)){
                pages.warm(target,current,0,t.blocks,load);
                return 0;
            }
        }
        if(upcoming&&upcoming!=current&&upcoming<=dir->tracks){
            auto& target=pages.destination;
            // Do not chase a changing cursor while a door is opening.
            // A shared song is warmed only once its fade has begun.
            if(!target.count||target.track!=upcoming){
                unsigned pos=resume(upcoming,left+7);
                pages.warm(target,upcoming,pos,dir->track[upcoming].blocks,load);
            }
        }
        return 0;
    }
};
}
