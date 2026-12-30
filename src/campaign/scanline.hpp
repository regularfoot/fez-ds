#pragma once
#include "catalog.hpp"

// ARM946E-S has no vector extension. Aligned multiple-word transfers
// reduce loop overhead and permit burst writes for long rows. The host
// implementations below have the same limits and memory layout.
namespace campaign::scanline {
// Full 256-pixel rows of RGB555 or paired 16-bit depth samples.
inline void fill(void* dest,unsigned color,unsigned count){
    if(!count)return;
    auto* out=static_cast<unsigned*>(dest);
    auto* end=out+128*count;
#if defined(FEZ_FULL) && defined(__arm__)
    asm volatile(
        "mov r2, %[ink]\n mov r3, %[ink]\n mov r4, %[ink]\n mov r5, %[ink]\n"
        "mov r6, %[ink]\n mov r7, %[ink]\n mov r8, %[ink]\n mov r9, %[ink]\n"
        "1: stmia %[out]!, {r2-r9}\n"
        "stmia %[out]!, {r2-r9}\n"
        "stmia %[out]!, {r2-r9}\n"
        "stmia %[out]!, {r2-r9}\n"
        "cmp %[out], %[end]\n bne 1b\n"
        :[out]"+&r"(out):[ink]"r"(color),[end]"r"(end)
        :"r2","r3","r4","r5","r6","r7","r8","r9","cc","memory");
#else
    while(out!=end)*out++=color;
#endif
}

// The colour changes only where terrain covered the sky. A full
// screen of depth pairs can be read in order without touching colour.
inline void water(Pixel* dst,const int16_t* depth,Pixel body,Pixel deep,unsigned rows){
    if(!rows)return;
    auto* out=reinterpret_cast<unsigned*>(dst);
    auto* src=reinterpret_cast<const unsigned*>(depth);
    unsigned shallow=body*0x10001u,solid=deep*0x10001u;
    unsigned split0=unsigned(deep)|(unsigned(body)<<16);
    unsigned split1=unsigned(body)|(unsigned(deep)<<16);
    for(unsigned n=128*rows;n;--n){
        unsigned z=*src++^0x80808080u;
        *out++=!z?shallow:!(z&65535)?split1:z<65536?split0:solid;
    }
}

// Test all 32 rows once, even if a future sheet has holes off-centre.
// Any gap on the left or right falls back to the masked compositor.
inline bool coverage(const Pixel* src,bool& opaque){
    auto* p=reinterpret_cast<const unsigned*>(src);
    unsigned sides=0x80008000,middle=sides;
    for(int y=0;y<32;y++,p+=48)for(int x=0;x<16;x++){
        sides&=p[x]&p[x+32];
        middle&=p[x+16];
    }
    opaque=middle==0x80008000;
    return sides==0x80008000;
}

// For d < 0, each signed depth z passes iff z and z+(-d-1) both
// have the sign bit set. A carry into the high half can only happen
// when the low half already failed, so it cannot make a row pass.
// A single nearer pixel sends the entire row to the scalar test.
inline bool clearStrip(const int16_t* z,unsigned bias){
    auto* p=reinterpret_cast<const unsigned*>(z);
    unsigned mask=0x80008000;
    auto* end=p+48;
#if defined(FEZ_FULL) && defined(__arm__)
    asm volatile(
        "1: ldmia %[p]!, {r2-r5}\n"
        "and %[m], %[m], r2\n add r2, r2, %[k]\n"
        "and %[m], %[m], r3\n add r3, r3, %[k]\n"
        "and %[m], %[m], r4\n add r4, r4, %[k]\n"
        "and %[m], %[m], r5\n add r5, r5, %[k]\n"
        "and %[m], %[m], r2\n and %[m], %[m], r3\n"
        "and %[m], %[m], r4\n and %[m], %[m], r5\n"
        "cmp %[p], %[e]\n bne 1b\n"
        :[p]"+&r"(p),[m]"+&r"(mask):[k]"r"(bias),[e]"r"(end)
        :"r2","r3","r4","r5","cc","memory");
#else
    while(p<end){
        unsigned a=p[0],b=p[1],c=p[2],d=p[3];p+=4;
        mask&=a&b&c&d;
        mask&=(a+bias)&(b+bias)&(c+bias)&(d+bias);
    }
#endif
    return mask==0x80008000;
}

// A one-pixel shift makes the aligned inner spans of an odd-positioned
// sheet match the alignment of the destination. Do this once per cel.
// The caller owns an extra halfword after the last row.
inline void shiftRight(Pixel* src){
    auto* p=reinterpret_cast<unsigned*>(src);
    unsigned prev=0;
    for(int j=0;j<96*32/2;j++){
        unsigned next=p[j];
        p[j]=(next<<16)|(prev>>16);
        prev=next;
    }
    src[96*32]=Pixel(prev>>16);
}

// Either 32/96 pixels or 30/94 between two unpaired edges.
// Aligned transfers of 16 pixels and a tail of at most seven words.
__attribute__((noinline)) inline void opaqueStrip(Pixel* dst,int16_t* z,const Pixel* src,unsigned pair,unsigned width){
    if(width<16||(width&1))return;
    unsigned* dp=reinterpret_cast<unsigned*>(dst);
    const unsigned* ip=reinterpret_cast<const unsigned*>(src);
    unsigned* zp=reinterpret_cast<unsigned*>(z);
#if defined(FEZ_FULL) && defined(__arm__)
    unsigned blocks=width/16;
    auto* end=ip+8*blocks;
    asm volatile(
        "1: ldmia %[i]!, {r2-r9}\n stmia %[o]!, {r2-r9}\n"
        "cmp %[i], %[e]\n bne 1b\n"
        "mov r2, %[p]\n mov r3, %[p]\n mov r4, %[p]\n mov r5, %[p]\n"
        "mov r6, %[p]\n mov r7, %[p]\n mov r8, %[p]\n mov r9, %[p]\n"
        "2: stmia %[z]!, {r2-r9}\n subs %[w],%[w],#1\n bne 2b\n"
        :[o]"+&r"(dp),[i]"+&r"(ip),[z]"+&r"(zp),[w]"+&r"(blocks):[e]"r"(end),[p]"r"(pair)
        :"r2","r3","r4","r5","r6","r7","r8","r9","cc","memory");
    for(unsigned j=0;j<(width&15)/2;j++){
        dp[j]=ip[j];zp[j]=pair;
    }
#else
    __builtin_memcpy(dp,ip,2*width);
    for(unsigned i=0;i<width/2;i++)zp[i]=pair;
#endif
}
} // namespace campaign::scanline
