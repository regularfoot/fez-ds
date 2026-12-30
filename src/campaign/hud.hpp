#pragma once
#include "viewer.hpp"
#include "slots.hpp"
namespace campaign {
#ifdef FEZ_FULL
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
struct Display {
    Pixel* p;
    static constexpr Pixel white=0xffff;
    const Font& glyph(char16_t c)const{
        auto f=bank.letters();unsigned n=bank.catalog().letterCount;
        unsigned lo=0;
        while(lo<n){unsigned j=(lo+n)/2;if(f[j].code<c)lo=j+1;else n=j;}
        if(lo<bank.catalog().letterCount&&f[lo].code==c)return f[lo];
        return f[0];
    }
    int length(const char16_t* s)const{
        int w=0;while(*s)w+=glyph(*s++).advance;return w;
    }
    void text(int x,int y,const char16_t* s,Pixel color=white,bool small=false){
        int w=length(s);
        int k=small||w>247?2:1,pen=0;
        x-=w/(2*k);
        for(;*s;s++){
            auto& g=glyph(*s);
            for(unsigned j=0;j<g.height;j+=k)for(unsigned i=0;i<g.width;i+=k){
                if(!(g.rows[j]&(1u<<i)))continue;
                int u=x+(pen+g.left+int(i))/k,v=y+(g.top-8+int(j))/k;
                if(unsigned(u)<256&&unsigned(v)<192)p[v*256+u]=color;
            }
            pen+=g.advance;
        }
    }
    struct Status {
        unsigned location,bits,anti,keys,warning;
        int door;
        unsigned lock,hint;
    } previous{};
    bool cached=false,updated=true;
};
}
#ifdef FEZ_FULL
#pragma GCC pop_options
#endif
