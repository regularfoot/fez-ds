#pragma once
#include "catalog.hpp"
#include "packed.hpp"
#include <string.h>

namespace campaign::turns {
// Preserve the existing logical file, including all references shared
// by normal play and first person. Large terrain reads use contiguous
// sectors. Only non-terrain blocks go through the bounded decoder.
constexpr unsigned Magic=0x31505344,Unit=4096,Extra=0x40000000u;
constexpr unsigned Direct=0x80000000u,Mask=Unit-1;
struct Header {
    unsigned magic,original,extra,end;
    unsigned reserved[124];
};
static_assert(sizeof(Header)==512);
struct Quarter {
    Sheet view[Views];
    unsigned enabled;
    uint8_t reserved[512-Views*sizeof(Sheet)-4];
};
static_assert(sizeof(Quarter)==512&&Views==12);

struct Reader {
    Header header;
    unsigned page[128],tableAt,last;
    alignas(4) uint8_t packedData[Unit],cache[Unit];
    template<class Raw> bool open(unsigned total,Raw raw){
        last=tableAt=~0u;
        return raw(0,&header,sizeof header)&&header.magic==Magic&&
            header.original>=sizeof(Index)&&header.original<Extra&&
            header.extra>=512+((header.original+Mask)/Unit)*4&&
            header.extra%512==0&&header.extra<=total&&
            header.end==total&&total-header.extra>=LocationCount*512;
    }
    template<class Raw> bool descriptor(unsigned id,unsigned& desc,Raw raw){
        unsigned line=id/128;
        if(tableAt!=line){
            tableAt=~0u;
            if(!raw(512+line*512,page,512))return false;
            tableAt=line;
        }
        desc=page[id&127];return true;
    }
    // Camera sheets are contiguous in the physical file. Resolve only
    // such spans for asynchronous I/O. Other assets stay synchronous.
    template<class Raw> bool direct(unsigned pos,unsigned n,unsigned& address,Raw raw){
        if(!n||((pos|n)&511))return false;
        if(pos>=Extra){
            unsigned at=pos-Extra;
            if(at>header.end-header.extra||n>header.end-header.extra-at)return false;
            address=header.extra+at;return true;
        }
        if(pos>=header.original||n>header.original-pos)return false;
        unsigned desc,head=pos&Mask;
        if(!descriptor(pos/Unit,desc,raw)||!(desc&Direct)||n>(1+(desc&511))*Unit-head)return false;
        address=(desc&~(Direct|511u))+head;
        return address<=header.extra&&n<=header.extra-address;
    }
    template<class Raw> bool read(unsigned pos,void* out,unsigned n,Raw raw){
        if(pos>=Extra){
            unsigned at=pos-Extra;
            if(at>header.end-header.extra||n>header.end-header.extra-at)return false;
            return raw(header.extra+at,out,n);
        }
        if(pos>header.original||n>header.original-pos)return false;
        auto dst=static_cast<uint8_t*>(out);
        while(n){
            unsigned id=pos/Unit,head=pos&Mask,part=Unit-head;
            if(part>n)part=n;
            if(last==id)memcpy(dst,cache+head,part);
            else{
                unsigned desc;
                if(!descriptor(id,desc,raw))return false;
                if(desc&Direct){
                    // Raw runs include the terrain. Coalesce consecutive
                    // pages so a camera turn needs one sequential read.
                    unsigned count=part+(desc&511)*Unit;
                    part=n<count?n:count;
                    unsigned src=(desc&~(Direct|511u))+head;
                    if(src>header.extra||part>header.extra-src||!raw(src,dst,part))return false;
                }else{
                    unsigned bytes=desc&Mask,src=(desc>>12)*512;
                    if(!bytes||src>=header.extra||bytes>header.extra-src||
                       !raw(src,packedData,bufWidth(bytes)))return false;
                    auto target=part==Unit?dst:cache;
                    if(target==cache)last=~0u;
                    if(!fez::packed::decode(packedData,bytes,target,Unit))return false;
                    if(target==cache){last=id;memcpy(dst,cache+head,part);}
                }
            }
            pos+=part;dst+=part;n-=part;
        }
        return true;
    }
};
}
