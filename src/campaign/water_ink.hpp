#pragma once
#include "weather.hpp"

namespace campaign {
// Both renderers use the source palette and the same night tint. The
// geometry for contact damage stays in Room::waterline().
struct WaterInk {
    struct Colors { unsigned body,deep,below,crest; };
    static constexpr Colors swatch[]={
        {0,0,0,0},
        {0xfe753d,0xa24c28,0xfe9f5b,0xffcdaf},
        {0x001aae,0x150054,0x3751e6,0xffffff},
        {0x0000d1,0x000096,0x0000ff,0x0000ff},
        {0x397f52,0x314620,0x40c4ae,0x40c4ae},
        {0xab01c2,0x67094c,0xdf34f7,0xfefefe},
        {0x8bff2f,0x86a700,0xafda00,0xcff9b8}
    };
    static_assert(Green+1==sizeof swatch/sizeof swatch[0]);
    float light[3];
    WaterInk(const Game& g,const SkyAsset& sky){
        auto& room=g.room();
        unsigned hour=unsigned(g.sun.hour*256)%(24*256);
        unsigned a=sky.color[hour>>8][4],b=sky.color[((hour>>8)+1)%24][4];
        float f=(sky.changing&1)?.4f*g.sun.night():0;
        float diffuse=room.info.liquid==Sewer?1.f:room.info.diffuse;
        for(int k=0;k<3;++k){
            unsigned shift=16-8*k;
            int fog=Weather::mix((a>>shift)&255,(b>>shift)&255,hour&255);
            light[k]=diffuse*(1-f)+fog*(f/255);
        }
    }
    Pixel lit(unsigned rgb)const{
        unsigned out=0x8000;
        for(int k=0;k<3;++k){
            int c=Weather::nearest(((rgb>>(8*k))&255)*light[k]);
            out|=unsigned(c<0?0:c>255?31:c>>3)<<(5*k);
        }
        return out;
    }
    static float level(const Game& g){return g.room().water-.5f+g.air.water.delta;}
};
}
