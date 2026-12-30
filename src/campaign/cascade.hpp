#pragma once
#include "catalog.hpp"

namespace campaign {
// Shared by the side views and the paused glasses view. The authored
// stream faces -Z, the foam faces +Z. Both use a two-sided plane.
struct WaterfallView {
    const Cascade* sheet;
    float x,z,top,bottom;
    bool spray;
    unsigned stream,foam;

    static WaterfallView at(const Game& g,const Sprite& s){
        auto& r=g.room();
        float top=s.pos.y+r.offsets[(s.id>>16)&255]+s.dz*.5f;
        float bottom=top-s.dz,water=r.water-.6875f;
        return {r.cascade.data,s.pos.x,s.pos.z,top,fmaxf(bottom,water),bottom<=water,
                Cascade::frame(false,g.elapsed,g.waterfall),Cascade::frame(true,g.elapsed,g.waterfall)};
    }
    static const Sprite* find(const Room& r){
        if(!r.cascade.data)return nullptr;
        for(unsigned j=0;j<r.info.sprites;++j){
            auto& s=r.sprites[j];
            if(s.type==Decoration&&r.planes[s.id>>24].actor()==79)return &s;
        }
        return nullptr;
    }
    // One byte in the original 8x8 Morton layout stores a 2x2 square.
    // Decode directly into the scratch buffer, without a 64 KiB RGBA atlas.
    template<class T> void decode(unsigned frame,T* out,const T* colors) const{
        const auto* src=sheet->cels[frame];
        unsigned w=frame>=192?128:96,h=frame>=192?24:32;
        if constexpr(sizeof(T)==2){
            if(!(uintptr_t(out)&3)){
                // Each nibble is a horizontal pair. Decode one 4x4
                // Morton block with four bytes and eight aligned stores.
                unsigned pairs[16];
                for(int i=0;i<16;++i)pairs[i]=unsigned(colors[i&3])|(unsigned(colors[i>>2])<<16);
                auto* base=reinterpret_cast<unsigned*>(out);
                unsigned stride=w/2;
                for(unsigned y=0;y<h;y+=8)for(unsigned x=0;x<stride;x+=4){
                    unsigned* p=base+y*stride+x;
                    for(unsigned q=0;q<4;q++){
                        unsigned* to=p+(q&1)*2+(q>>1)*4*stride;
                        for(unsigned row=0;row<2;row++,to+=2*stride){
                            unsigned a=src[0],b=src[1];src+=2;
                            to[0]=pairs[a&15];to[1]=pairs[b&15];
                            to[stride]=pairs[a>>4];to[stride+1]=pairs[b>>4];
                        }
                    }
                }
                return;
            }
        }
        for(unsigned y=0;y<h;y+=8)for(unsigned x0=0;x0<w;x0+=8)
            for(unsigned k=0;k<16;k++){
                unsigned u=2*(k&1)+(k&4),v=(k&2)+((k&8)>>1);
                T* p=out+(y+v)*w+x0+u;
                unsigned a=*src++;
                p[0]=colors[a&3];p[1]=colors[(a>>2)&3];
                p[w]=colors[(a>>4)&3];p[w+1]=colors[a>>6];
            }
    }
    void palette(Pixel (&colors)[4]) const{
        for(unsigned k=0;k<4;k++){
            unsigned c=sheet->colors[k];
            colors[k]=(c&255)<128?0:Pixel(0x8000|((c>>27)&31)|((c>>14)&992)|((c>>1)&31744));
        }
    }
    // The handheld's texture sampler can repeat only the entire image.
    // Each stream strip instead shares the exact edge of the previous one.
    template<class Emit>void strips(Emit emit) const{
        if(top<=bottom)return;
        for(float start=top;start>bottom;start-=2)
            emit(x,z-1.f/32,start,fmaxf(start-2,bottom),false);
        if(spray)emit(x,z-1.f/16,bottom+1.5f,bottom,true);
    }
};
}

