#pragma once
#include <stdint.h>
#include <string.h>

namespace twl {
// 4 MiB at 0x02400000 contains the ARM9i marker, sector directory
// and working area. 0x02800000..0x02bfffff caches ROM data. Only
// untouched pages can be loaned to the side-view tile decoder.
// The two processors still share the original uncached mailbox.
constexpr unsigned IndexAddress=0x02400200,WorkAddress=0x02410000;
constexpr unsigned WorkBytes=0x02800000-WorkAddress,DataAddress=0x02800000;
struct RomCache {
    static constexpr unsigned Slots=8192,Block=512,Bytes=Slots*Block;
    static constexpr unsigned Group=8,Page=Group*Block,Pages=Slots/Group;
    enum { Cold, InUse, Borrowed };
    struct Index {
        unsigned keys[Slots];
        uint8_t owner[Pages];
#ifndef FEZ_RETAIL
        unsigned hit,miss,reads;
#endif
        void reset(){memset(this,0,sizeof *this);}
    };
    static_assert(sizeof(Index)<=WorkAddress-IndexAddress);
    Index* index;
    uint8_t* data;
    // A real ROM access always wins, including a partial read and a
    // wrap across the end of the table. Both users are on ARM9. ARM7
    // cannot target these pages, and the audio and save paths bypass them.
    void newRoom()const{
        if(index)memset(index->owner,Cold,sizeof index->owner);
    }
    uint8_t* borrow(unsigned page)const{
        if(!index||page>=Pages||index->owner[page]==InUse)return nullptr;
        if(index->owner[page]!=Borrowed){
            memset(index->keys+page*Group,0,Group*sizeof(unsigned));
            index->owner[page]=Borrowed;
        }
        return data+page*Page;
    }
    const uint8_t* loan(unsigned page)const{
        return index&&page<Pages&&index->owner[page]==Borrowed?data+page*Page:nullptr;
    }
    // Keep an SD read contiguous on a cold miss. Transfer the exact
    // requested sectors only. Never publish an incomplete read.
    template<class Read>
    bool read(unsigned address,void* out,unsigned n,Read disk){
        if(!index||!n||((address|n)&511)||n>65536)return disk(address,out,n);
        auto dst=static_cast<uint8_t*>(out);
        unsigned sector=address/Block,blocks=n/Block;
        auto& table=index->keys;
        unsigned head=sector&(Slots-1);
        for(unsigned j=head/Group;j<=(head+blocks-1)/Group;j++)
            index->owner[j&(Pages-1)]=InUse;
        unsigned prior=0;
        while(prior<blocks&&table[(head+prior)&(Slots-1)]==sector+prior+1)++prior;
        if(prior){
            unsigned count=Slots-head;
            if(count>prior)count=prior;
            memcpy(dst,data+head*Block,count*Block);
            if(prior>count)memcpy(dst+count*Block,data,(prior-count)*Block);
#ifndef FEZ_RETAIL
            index->hit+=prior;
#endif
            if(prior==blocks)return true;
        }
        address+=Block*prior;dst+=Block*prior;blocks-=prior;sector+=prior;
        if(!disk(address,dst,blocks*Block))return false;
#ifndef FEZ_RETAIL
        ++index->reads;index->miss+=blocks;
#endif
        head=sector&(Slots-1);
        unsigned count=Slots-head;
        if(count>blocks)count=blocks;
        memcpy(data+Block*head,dst,count*Block);
        if(blocks>count)memcpy(data,dst+Block*count,(blocks-count)*Block);
        for(unsigned j=0;j<blocks;++j)table[(head+j)&(Slots-1)]=sector+j+1;
        return true;
    }
};
#if defined(FEZ_DSI) && defined(__arm__)
inline bool expanded(){
    // Only the TWL build carries this marker in the ARM9i section.
    // Do not probe by writing to potentially mirrored addresses.
    return (*reinterpret_cast<volatile unsigned*>(0x04004008)&0x8000)&&
        *reinterpret_cast<volatile unsigned*>(0x02400000)==0x49445a46;
}
inline uint8_t* work(){return expanded()?reinterpret_cast<uint8_t*>(WorkAddress):nullptr;}
inline RomCache cache(){
    return {expanded()?reinterpret_cast<RomCache::Index*>(IndexAddress):nullptr,
            reinterpret_cast<uint8_t*>(DataAddress)};
}
#elif defined(FEZ_TWL_TEST)
alignas(32) inline uint8_t extra[WorkBytes];
inline bool useExtra=true;
inline uint8_t* work(){return useExtra?extra:nullptr;}
inline RomCache cache(){
    static RomCache::Index directory{};
    alignas(32) static uint8_t sectors[RomCache::Bytes];
    return {useExtra?&directory:nullptr,sectors};
}
#else
inline uint8_t* work(){return nullptr;}
inline RomCache cache(){return {nullptr,nullptr};}
#endif
}
