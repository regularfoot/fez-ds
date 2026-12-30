#pragma once
#include <stdint.h>
namespace opening {
enum { Poly=0, Trap=65, Trixel=66, Notice=116, Title=117, Flight=118, Sky=218, Diagnostics=219, Check=220, Pulse=221, LogoIdle=229, Journey=261, Total=412 };
struct Header {
    unsigned magic,offset[Total+1],lines;
    uint16_t icons[2][16*16];
    struct Credit {unsigned head;char16_t line[80];} credits[256];
};
constexpr unsigned Directory=(sizeof(Header)+511)&~511u;
// Reject mixed versions before interpreting the offsets or credits.
constexpr unsigned Code=0x324d5a46u^(unsigned(Total)<<8);
constexpr unsigned MaxFrame=100352;
inline bool unpack(const uint16_t* p,unsigned words,uint16_t* out){
    unsigned n=0;
    while(words&&n<256*192){
        unsigned v=*p++;--words;
        if(v&32768){out[n++]=uint16_t(v);continue;}
        if(!v||!words||n+v>256*192)return false;
        uint16_t color=*p++;--words;
        while(v--)out[n++]=color;
    }
    return n==256*192;
}
}
