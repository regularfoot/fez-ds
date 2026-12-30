#pragma once
#include "arc_data.hpp"
#include "../dsi/extra.hpp"

namespace village::arc {
// The launcher has the whole work region to itself. Do not touch the
// sector cache, the first-person atlas, or the music and journal pages.
struct TwlPages {
    static constexpr unsigned Slots=twl::WorkBytes/Page;
    static_assert(Slots>=4*Steps&&Slots<=6*Steps&&Slots<32);
    static_assert(Slots*Page<=twl::WorkBytes);
    uint8_t* mem=twl::work();
    uint16_t keys[Slots]{},pending[Slots]{};
    unsigned plan=~0u,pinned=0,first=0,end=0;
    unsigned current=Count,slot=0,filled=0;
    static int band(unsigned id){return id<2*Angles*Bands?int(id/Angles%Bands):0;}
    unsigned lookup(unsigned id)const{
        for(unsigned j=0;j<Slots;++j)if(keys[j]==id+1)return j;
        return Slots;
    }
    void queue(unsigned id){
        unsigned here=lookup(id);
        if(here==Slots)pending[end++]=id;
        else pinned|=1u<<here;
    }
    void schedule(bool outside,bool tower,int visit,int side,int top){
        int b=outside?bandFor(top):0;
        int other=top-b*Stride*8>=Stride*4?1:-1;
        if(!b)other=1;
        if(b==Bands-1)other=-1;
        int count=outside?Angles:Poses;
        int center=side*(count/4);
        unsigned id=pageNumber(outside,tower,visit,center*2,b);
        unsigned tag=2*id+unsigned(outside&&other>0);
        if(plan==tag)return;
        plan=tag;first=end=pinned=0;
        auto around=[&](int row,int start,int stop){
            for(int i=start;i<stop;i++){
                int delta=(i&1)?-(i+1)/2:i/2;
                int a=(center+delta+count)%count;
                queue(pageNumber(outside,tower,visit,2*a,row));
            }
        };
        if(!outside){around(0,0,count);return;}
        // Both directions on this floor first. At a height boundary
        // also cover the entire adjacent quarter in either direction.
        around(b,0,2*Steps);
        around(b+other,0,2*Steps);
        if(b>0&&b<Bands-1)around(b-other,0,Slots-4*Steps);
        else around(b,2*Steps,Slots-2*Steps);
    }
    template<class Read>
    const Pack* access(const Directory& book,unsigned total,unsigned id,bool ahead,Read read){
        if(!mem||id>=Count)return nullptr;
        unsigned n=bytes(book,id),src=book.sector[id]*512u;
        if(n<sizeof(Slice)||n>Page-sizeof(Pack)||src<Header||src>total||n>total-src)return nullptr;
        unsigned here=lookup(id);
        if(here<Slots)return reinterpret_cast<Pack*>(mem+here*Page);
        if(!ahead)plan=~0u;
        if(current!=id||(pinned&(1u<<slot))){
            // An immediate request can supersede an incomplete read.
            // ARM7 only knows the dedicated staging page, never this slot.
            current=id;filled=0;
            unsigned pick=Slots;
            for(unsigned j=0;j<Slots;++j)if(!(pinned&(1u<<j))){
                pick=j;
                if(!keys[j])break;
            }
            if(pick==Slots)pick=0;
            slot=pick;keys[slot]=0;
        }
        auto data=mem+slot*Page;
        unsigned span=n-filled;
        if(ahead&&span>8192)span=8192;
        if(!read(src+filled,data+sizeof(Pack)+filled,span,ahead))return nullptr;
        filled+=span;
        if(filled!=n)return nullptr;
        auto pack=reinterpret_cast<Pack*>(data);
        reinterpret_cast<const Slice*>(data+sizeof(Pack))->bind(*pack,band(id));
        keys[slot]=id+1;
        current=Count;filled=0;
        return pack;
    }
    template<class Read>
    void prepare(const Directory& book,unsigned total,Read read){
        // Consume one completed request and enqueue at most one more.
        for(int i=0;i<2&&first<end;++i){
            unsigned id=pending[first];
            unsigned before=filled;
            if(access(book,total,id,true,read)){
                pinned|=1u<<slot;
                ++first;
            }else if(!filled||before==filled)break;
        }
    }
};
}
