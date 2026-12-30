#pragma once
#include "packed.hpp"
#include <stdint.h>
#include <string.h>

namespace campaign::turns {
// Tiles contain aligned RGB555 and depth words with many repeated
// pixels. Forward copies permit overlapping LZ4 matches. ARM9 cannot
// dereference unaligned words. Neither side gets a padding allowance.
using Word=uint32_t __attribute__((may_alias));
using Half=uint16_t __attribute__((may_alias));
inline void matchBytes(uint8_t* d,unsigned back,unsigned count){
    if(back==1){memset(d,d[-1],count);return;}
    if(!(back&1)){
        if(uintptr_t(d)&1){*d=*(d-back);++d;--count;}
        if(!(back&3)||back==2){
            if(uintptr_t(d)&2){
                *reinterpret_cast<Half*>(d)=*reinterpret_cast<const Half*>(d-back);
                d+=2;count-=2;
            }
            if(back==2){
                Word pair=Word(*reinterpret_cast<const Half*>(d-2))*65537u;
                while(count>=4){*reinterpret_cast<Word*>(d)=pair;d+=4;count-=4;}
            }else{
                while(count>=4){
                    *reinterpret_cast<Word*>(d)=*reinterpret_cast<const Word*>(d-back);
                    d+=4;count-=4;
                }
            }
        }
        while(count>=2){
            *reinterpret_cast<Half*>(d)=*reinterpret_cast<const Half*>(d-back);
            d+=2;count-=2;
        }
    }
    while(count--){*d=*(d-back);++d;}
}
__attribute__((noinline)) inline bool tileDecode(const uint8_t* p,unsigned size,uint8_t* dst,unsigned room){
    auto start=dst;
    auto stop=p+size;
    while(p!=stop){
        unsigned key=*p++;
        size_t lit=key>>4;
        if(!fez::packed::length(p,stop,lit)||lit>size_t(stop-p)||lit>room)return false;
        if(lit>=12)memcpy(dst,p,lit);
        else for(unsigned j=0;j<lit;++j)dst[j]=p[j];
        dst+=lit;p+=lit;room-=lit;
        if(p==stop)return !room;
        if(stop-p<2)return false;
        unsigned back=p[0]|unsigned(p[1])<<8;
        p+=2;
        size_t len=key&15;
        if(!back||back>unsigned(dst-start)||!fez::packed::length(p,stop,len)||room<4||len>room-4)return false;
        len+=4;
        matchBytes(dst,back,len);
        dst+=len;room-=len;
    }
    return room==0;
}
}
