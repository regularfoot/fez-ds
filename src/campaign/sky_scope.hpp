#pragma once
#include "weather.hpp"

namespace campaign {
// The DS can scroll the horizon and project the stars independently.
// BG0 draws geometry. BG1 uses a 4-bit tile for each 8x8 LCD square in
// banks F/G, and BG3 scrolls the frozen RGB555 panorama in B. Keep the
// overlay beside the texture lookup table in the idle depth buffer.
struct SkyScope {
    struct Frame {
        int sx=256,sy=256,left=0,top=0;
        unsigned sample(int x,int y)const{
            return (((left+x*sx)>>8)&255)|((top+y*sy)&0xff00);
        }
    };
    struct Cloud {int16_t x,y,z;uint8_t mask,alpha;};
    Cloud clouds[CloudField::Count];
    unsigned stars,nclouds;
    int origin,height;
    bool layered;
    alignas(4) Pixel palette[256],ramp[192];
    int priorShift;
    void colors(int shift){
        if(priorShift==shift)return;
        priorShift=shift;
        for(int b=0;b<16;++b){
            int row=b*12+6+shift;
            auto bg=ramp[row<0?0:row>191?191:row];
            for(int j=0;j<14;++j)palette[16*b+j]=Weather::bleach(bg,(j*255+6)/13);
            // The original star map contains two colours. Screen-blend
            // each channel separately, just as on the village sky page.
            for(int j=0;j<2;++j){
                unsigned color=j?0xc2a9da:0x1d0831;
                unsigned out=0x8000;
                for(int k=0;k<3;++k){
                    unsigned a=((color>>(16-8*k))&255)*stars/15;
                    out|=Weather::mix((bg>>(5*k))&31,31,a)<<(5*k);
                }
                palette[16*b+14+j]=out;
            }
        }
    }
    // Two bits per horizon texel store the remaining sky coverage.
    uint32_t cover[256*256/16];
    uint32_t ink[256*192/8];
    static unsigned tile(int x,int y){
        return ((y>>3)*32+(x>>3))*8+(y&7);
    }
    static unsigned map(int i){
        return i|(unsigned(i/32*2/3)<<12);
    }
    static constexpr int Focal=33826; // round(256 * 96 / tan(36 degrees))
    // Longitude of the 512-wide star map repeats twice per revolution.
    // Elevation repeats every 90 degrees. One quarter-wave serves both.
    struct Wheel {
        struct Entry {int16_t cosine,sine;};
        Entry pairs[513]{};
        constexpr Wheel(){
            int16_t table[257]{};
            for(int i=0;i<=256;++i){
                double a=i*(3.14159265358979323846/512.),q=a*a;
                double f=a*(1-q/6*(1-q/20*(1-q/42*(1-q/72*(1-q/110*(1-q/156))))));
                table[i]=int16_t(f*4096+.5);
            }
            for(int i=-256;i<=256;i++){
                int a=i<0?-i:i;
                pairs[i+256]={table[256-a],int16_t(i<0?-table[a]:table[a])};
            }
        }
        int sine(int a)const{return pairs[a+256].sine;}
        int cosine(int a)const{return pairs[a+256].cosine;}
    };
    // Every visible star is in the positive, far half of the sky sphere.
    // Replace one soft integer division per star with its exact Q12 result.
    struct Scale {
        static constexpr int Low=2540,High=4100;
        // The inverse depth has a shallow slope in this interval.
        // Store the exact remainder after removing a 3/4 linear term.
        uint8_t delta[High-Low+1]{};
        static constexpr int base(int d){return 5096-((3*d)>>2);}
        static constexpr int exact(int d){return (Focal*256+d/2)/d;}
        constexpr Scale(){
            for(int d=Low;d<=High;++d)delta[d-Low]=uint8_t(exact(d)-base(d));
        }
        constexpr int operator()(int d)const{return base(d)+delta[d-Low];}
        constexpr bool valid()const{
            for(int d=Low;d<=High;++d)if((*this)(d)!=exact(d))return false;
            return true;
        }
    };
#ifdef FEZ_FULL
    __attribute__((noinline,optimize("Os")))
#endif
    void prepare(const Game& g,const int* eye,Weather& sky){
        auto& r=g.room();
        layered=sky.canScroll(g);
        stars=nclouds=0;
        auto& field=g.air.clouds;
        if(!sky.data.stars&&!field.masks)return;
        float night=g.sun.night();
        if(sky.data.stars){
            for(unsigned k=0;k<r.info.sprites;k++){
                const auto& s=r.sprites[k];if(s.type!=Stars)continue;
                stars=Weather::nearest(15*(r.rainy()?1:s.dx+night*(1-s.dx)));
                break;
            }
            // drawSky receives the snapped side-view camera in the port.
            // Only the cloud centres use the actual first-person eye.
            float unit=g.pixelsPerUnit();
            auto offset=[&](float x){
                return Weather::nearest(2*floorf(x*unit+.5f)/unit);
            };
            origin=256+384*int(r.side)+offset(g.camera.x);
            height=offset(g.camera.y)-128;
        }
        if(field.masks){
            // Side cameras skip the cold half of the sky. Reconstruct the
            // full ring once at the saved wind phase, without advancing it.
            auto copy=field;
            for(auto& c:copy.items)c.visibility=1;
            copy.tick(0,r.info.width,r.info.depth,0,g.camera.y,0,0,false);
            int strength=Weather::nearest(256-night*192);
            for(auto& p:copy.items){
                auto& a=clouds[nclouds++];
                a.x=Weather::nearest(p.x*64)-eye[0]*4;
                a.y=Weather::nearest(p.y*64)-eye[1]*4;
                a.z=Weather::nearest(p.z*64)-eye[2]*4;
                a.mask=p.mask;
                a.alpha=((p.layer==0?255:p.layer==1?154:77)*strength+128)>>8;
            }
        }
        if(!active())return;
        if(layered)memset(cover,0,sizeof cover);
        sky.gradient(ramp,g,0,192,false);
        priorShift=4096;
    }
    bool active()const{return stars||nclouds;}
    Frame window(const Backdrop& h,int side,int heading,int cp,int sp)const{
        Frame f;
        if(layered){
            f.sx=h.stepX;f.sy=h.stepY;
            f.left=128*256-128*f.sx+f.sx/2-(heading-side*16384)*4;
            f.top=128*256-96*f.sy+f.sy/2+int(132.17f*sp*f.sy/cp);
        }
        return f;
    }
    void dot(const Frame& f,int x,int y,unsigned shade){
        if(layered){
            unsigned i=f.sample(x,y);
            unsigned block=(cover[i>>4]>>((i&15)*2))&3;
            if(shade>=14){
                if(block>=2)return;
            }else shade=(shade*(3-block)+1)/3;
        }
        if(!shade)return;
        auto& pixel=ink[tile(x,y)];
        int shift=(x&7)*4;
        pixel=(pixel&~(15u<<shift))|(shade<<shift);
    }
    void draw(const Weather& sky,const Frame& f,int heading,int elevation,int co,int si,int cp,int sp){
        if(!active())return;
        colors(layered?int(132.17f*sp/cp):0);
        scanline::fill(ink,0,sizeof ink/512);
        for(unsigned i=0;i<nclouds;++i){
            auto& p=clouds[i];
            int z=-(p.x*si+p.z*co)>>12;
            int d=(z*cp-p.y*sp)>>12;
            if(d<=16)continue;
            auto& mask=sky.data.mask[p.mask];
            int u=(p.x*co-p.z*si)>>12,v=(z*sp+p.y*cp)>>12;
            if(u>d+2*mask.width||u< -d-2*mask.width||v>d+2*mask.height||v< -d-2*mask.height)continue;
            int scale=(4*Focal+d/2)/d;
            int l=128+((u*scale+8)>>4)-(mask.width*scale>>9);
            int t=96-((v*scale+8)>>4)-(mask.height*scale>>9);
            if(l>=256||t>=192||l+(mask.width*scale>>8)<0||t+(mask.height*scale>>8)<0)continue;
            for(unsigned k=mask.begin;k<mask.end;++k){
                auto& a=sky.spans[k];
                int x0=l+(a.x*scale>>8),x1=l+(((a.end+1)*scale+255)>>8);
                int y0=t+(a.y*scale>>8),y1=t+(((a.y+1)*scale+255)>>8);
                if(x0<0)x0=0;
                if(x1>256)x1=256;
                if(y0<0)y0=0;
                if(y1>192)y1=192;
                unsigned n=(13*p.alpha*a.alpha+1912)/(255*15);
                for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)dot(f,x,y,n);
            }
        }
        if(!stars)return;
        static constexpr Wheel curve{};
        static constexpr Scale scaleAt{};
        static_assert(scaleAt.valid(),"Star projection precision");
        int yaw=(heading+32)>>6,pitch=(elevation+32)>>6;
        // The largest azimuth in a rectilinear camera is at a corner.
        // Round outwards, including the last pixel and trig rounding.
        int top=cp-(((sp<0?-sp:sp)*3)>>2);
        int limit=132;
        while(limit<232&&curve.sine(limit)*top<curve.cosine(limit)*4096)limit+=4;
        // Connect only neighbouring lit texels in the source map. The
        // faint constellations must stay continuous even at the LCD edge.
        // Source texels arrive in scanline order. Keep the two LCD
        // coordinates and the next possible neighbour in one ARM word.
        unsigned left=0,above[512];
        scanline::fill(above,0,sizeof above/512);
        auto along=[&](unsigned point,int u,int v,unsigned color){
            struct {int x,y;} a{int(point>>16)&255,int(point>>24)};
            int dx=u-a.x,dy=v-a.y;
            if(unsigned(dx+3)>6||unsigned(dy+3)>6)return;
            if(unsigned(dx+1)>2||unsigned(dy+1)>2){
                dot(f,(a.x+u)>>1,(a.y+v)>>1,color);
                if(dx==3||dx== -3||dy==3||dy== -3)
                    dot(f,(a.x+u+1)>>1,(a.y+v+1)>>1,color);
            }
        };
        unsigned count=bank.catalog().starCount;
        int offset=yaw+256-origin;
        for(unsigned i=0;i<count;){
            unsigned row=sky.stars[i].y,start=i;
            int lat=((int(row)+height-pitch+128)&255)-128+pitch;
            if(lat>256||lat< -256){
                do ++i;while(i<count&&sky.stars[i].y==row);
                continue;
            }
            int c=curve.cosine(lat),y=curve.sine(lat);
            do{
                const auto& a=sky.stars[i];
                int lon=((a.x+offset)&511)-256;
                if(unsigned(lon+limit)>unsigned(limit*2))continue;
                int z=(curve.cosine(lon)*c+2048)>>12;
                int d=(z*cp+y*sp+2048)>>12;
                if(d<Scale::Low||d>Scale::High)continue;
                int x=(curve.sine(lon)*c+2048)>>12;
                int v=(y*cp-z*sp+2048)>>12;
                int scale=scaleAt(d);
                int u=128+((x*scale+32768)>>16);
                v=96+((v*scale+32768)>>16);
                if(unsigned(u)>=256||unsigned(v)>=192)continue;
                unsigned color=14+a.bright;
                dot(f,u,v,color);
                auto& prev=above[a.x];
                if(row&&uint16_t(prev)==row)along(prev,u,v,color);
                if(a.x&&uint16_t(left)==a.x&&i>start)along(left,u,v,color);
                unsigned point=(unsigned(u)<<16)|(unsigned(v)<<24);
                prev=point|(row+1);
                left=point|(a.x+1);
            }while(++i<count&&sky.stars[i].y==row);
        }
    }
#ifdef FEZ_FULL
    void configure(){
        if(!active())return;
        IO8(0x04000245)=0x81;IO8(0x04000246)=0x89;
        IO16(0x0400000a)=0x0f01;IO32(0x04000014)=0;
        for(int i=0;i<768;++i)IO16(0x06007800+i*2)=map(i);
    }
    void upload(){
        if(!active())return;
        for(int i=1;i<256;++i)IO16(0x05000000+i*2)=palette[i];
        IO32(0x040000d4)=reinterpret_cast<unsigned>(ink);
        IO32(0x040000d8)=0x06000000;
        IO32(0x040000dc)=0x84000000|(sizeof ink/4);
        while(IO32(0x040000dc)&0x80000000u){}
    }
#endif
};
}

