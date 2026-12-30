#pragma once
#include <stdint.h>

namespace glasses {
// Four margins, in native texture pixels. A transparent texel still
// occupies time on a DS scanline, even if the depth buffer rejects it.
// Keep all interior holes and the original projection and UV scale.
struct TileBounds {
    static unsigned measure(const uint8_t* src,unsigned w,bool narrow){
        unsigned x=0,y=0;
        auto words=reinterpret_cast<const uint32_t*>(src);
        for(unsigned j=0;j<w;++j){
            unsigned bits;
            if(narrow){
                // An eight-wide two-bit row occupies half a word.
                bits=w==16?words[j]:unsigned(uint16_t(words[j/2]>>((j&1)*16)));
                bits=(bits|(bits>>1))&0x55555555u;
            }else{
                auto row=words+(j*(w>>3));
                unsigned a=row[0],b=w==16?row[1]:0;
                a|=a>>2;b|=b>>2;
                a=(a|(a>>1))&0x11111111u;
                b=(b|(b>>1))&0x11111111u;
                bits=(a|(b<<1));
            }
            x|=bits;
            if(bits)y|=1u<<j;
        }
        if(!x)return 0;
        if(!narrow){
            unsigned a=x&0x11111111u,b=(x>>1)&0x11111111u;
            // Each non-empty nibble has one bit set. Use its offset
            // within the corresponding half for the first/last column.
            unsigned l=a?__builtin_ctz(a)/4:8+__builtin_ctz(b)/4;
            unsigned r=b?16-__builtin_clz(b)/4:8-__builtin_clz(a)/4;
            x=l|((w-r)<<4);
        }else x=unsigned(__builtin_ctz(x)/2)|((w-16+__builtin_clz(x)/2)<<4);
        return x|(__builtin_ctz(y)<<8)|((w-32+__builtin_clz(y))<<12);
    }
    // The U axis is vertical on a side wall. Mirroring always affects
    // U, even when it reverses the order within each strip. A byte of
    // 0xff is reserved for an empty column (no possible pair of margins).
    static void strips(uint8_t* dst,const uint8_t* src,int width,bool narrow,bool mirror,bool front){
        unsigned b=narrow?2:4,mask=(1u<<b)-1;
        for(int i=0;i<width;++i){
            int first=width,last=-1;
            for(int j=0;j<width;++j){
                int u=front?i:j,v=front?j:i;
                if(mirror)u=width-1-u;
                unsigned bit=(v*width+u)*b;
                if(src[bit>>3]&(mask<<(bit&7))){
                    if(j<first)first=j;
                    last=j;
                }
            }
            dst[i]=last<0?255:first|((width-1-last)<<4);
        }
    }
    static unsigned flipped(unsigned margins){
        return (margins&0xff00)|((margins&15)<<4)|((margins>>4)&15);
    }
    int u0,u1,v0,v1;
    // At a moving cut edge leave 1/8 texel on the transparent side.
    // The full tile still uses the original one-unit UV inset. Map any
    // newly introduced edges to the same affine ramp to within 1/32 texel.
    void moving(int size){
        // Keep the original projected edge whenever trimming that
        // direction would save less than half of a texture span.
        if(u1-u0>size/2){u0=0;u1=size;}
        if(v1-v0>size/2){v0=0;v1=size;}
        if(u0)u0-=2;
        if(v0)v0-=2;
        if(u1<size)u1+=2;
        if(v1<size)v1+=2;
    }
    static int movingUV(int x,int size){
        return x+1-((x*2+size/2)>>(size==256?8:7));
    }
    TileBounds(unsigned edges,int size=256):
        u0((edges&15)*16),u1(size-((edges>>4)&15)*16),
        v0(((edges>>8)&15)*16),v1(size-(edges>>12)*16){}
};
}
