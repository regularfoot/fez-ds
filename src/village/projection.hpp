#pragma once
#include "dot.hpp"
#include "cards.hpp"

// Both DS renderers feed this projection. The village uses a wrapping
// tile cache while the campaign writes directly to the top framebuffer.
namespace projection {
using namespace fez;
#include "../../build/light_tiles.inc"
using Ink=uint16_t;
struct Point { int x,y; };
inline int nearest(float x){return int(x+(x<0?-.5f:.5f));}
inline int magnitude(int a){return a<0?-a:a;}
inline Ink fade(Ink c,int n){
    if(n>=32)return c;
    return (((c&31775)*n>>5)&31775)|(((c&992)*n>>5)&992);
}
inline Ink add(Ink a,Ink b){
    unsigned r=(a&31)+(b&31),g=(a&992)+(b&992),v=(a&31744)+(b&31744);
    return 32768|(r>31?31:r)|(g>992?992:g)|(v>31744?31744:v);
}
inline Ink hue(float h,float gain){
    auto channel=[&](float shift){
        float u=h+shift;u-=int(u/6)*6;
        return unsigned(31*bounded(gain*bounded(fabsf(u-3)-1))+.5f);
    };
    return channel(0)|(channel(4)<<5)|(channel(2)<<10);
}
template<class Plot>
void line(Point a,Point b,Plot plot){
    int dx=b.x-a.x,dy=b.y-a.y;
    int n=magnitude(dx)>magnitude(dy)?magnitude(dx):magnitude(dy);
    if(!n)return;
    int x=a.x*65536+32768,y=a.y*65536+32768;
    dx=dx*65536/n;dy=dy*65536/n;
    for(int j=0;j<n;j++,x+=dx,y+=dy)
        if(unsigned(x>>16)<256&&unsigned(y>>16)<192)plot(x>>16,y>>16);
}
// Scan pixel centres, including the upper and left edges only. No
// triangulation seam through translucent or additive faces.
// Share the edge walker between the halo, coloured planes and solid
// geometry. Only instantiate the short pixel loop for each blend mode.
struct Outline {
    int lo,hi,l[192],r[192];
    __attribute__((noinline)) void scan(Point a,Point b,Point c,Point d){
        Point p[]={a,b,c,d,a};
        lo=192;hi=0;
        for(int i=0;i<4;i++){if(p[i].y<lo)lo=p[i].y;if(p[i].y>hi)hi=p[i].y;}
        if(lo<0)lo=0;
        if(hi>192)hi=192;
        if(lo>=hi)return;
        // The large ceremonial planes use eighth-pixel X coordinates.
        // Regular quads are still clipped by spans() at 256 pixels.
        for(int y=lo;y<hi;y++){l[y]=2048;r[y]=0;}
        for(int i=0;i<4;i++){
            Point u=p[i],v=p[i+1];
            if(u.y==v.y)continue;
            if(u.y>v.y){u=p[i+1];v=p[i];}
            int y=u.y<lo?lo:u.y,end=v.y>hi?hi:v.y;
            if(y>=end)continue;
            int dx=(v.x-u.x)*4096/(v.y-u.y);
            int x=u.x*4096+(y-u.y)*dx+dx/2+2048;
            for(;y<end;y++,x+=dx){
                int t=x>>12;
                if(t<l[y])l[y]=t;
                if(t>r[y])r[y]=t;
            }
        }
    }
};
template<class Plot>
void spans(Point a,Point b,Point c,Point d,Plot plot){
    Outline q;
    q.scan(a,b,c,d);
    for(int y=q.lo;y<q.hi;y++){
        int last=q.r[y]>256?256:q.r[y];
        int first=q.l[y]<0?0:q.l[y];
        if(first<last)plot(y,first,last);
    }
}
template<class Plot>
void quad(Point a,Point b,Point c,Point d,Plot plot){
    spans(a,b,c,d,[&](int y,int first,int last){
        for(int x=first;x<last;x++)plot(x,y);
    });
}
template<class PixelOp>
void flare(int u,int v,int size,int gain,const Ink* data,PixelOp plot){
    if(!gain||size<2)return;
    int x0=u-size/2,y0=v-size/2;
    int delta=32*65536/size;
    int end=x0+size<256?x0+size:256,bottom=y0+size<192?y0+size:192;
    for(int y=y0<0?0:y0;y<bottom;y++){
        auto row=data+32*((delta*(y-y0)+delta/2)>>16);
        int x=x0<0?0:x0,k=(x-x0)*delta+delta/2;
        for(;x<end;x++,k+=delta){
            Ink value=row[k>>16];
            if(value)plot(x,y,fade(value,gain));
        }
    }
}
struct Range { uint16_t left,right; };
struct FaceRows { Range span[192][24]; };

inline constexpr unsigned short dotFaces[][4]={
    {0x1320,0x9ba8,0x8910,0xce64},{0x5731,0xdfb9,0x8a20,0xdf75},
    {0x4675,0xcefd,0xab32,0xc804},{0x0264,0x8aec,0xb913,0xea26},
    {0x1540,0x9dc8,0xcd54,0xbf73},{0x3762,0xbfea,0xef76,0x9d51}};

template<bool large=false,bool externalGlow=false,class Get,class Set>
__attribute__((noinline)) void companion(Point at,const DotLight& light,float clock,float spin,
                                      float yaw,float scale,float pitch,float opacity,Get get,Set set,FaceRows* scratch=nullptr,const Ink* image=nullptr){
    if(scale<=0||pitch<=0)return;
    auto lit=[&](int x,int y,Ink c){if(c)set(x,y,add(get(x,y),c));};
    if constexpr(!externalGlow){
        float base=.675f*scale+.325f;
        float size=base+(2*base*sqrtf(2*base)-base)*opacity;
        if(opacity==1)flare(at.x,at.y,nearest(8*scale*pitch),14,halo,lit);
        flare(at.x,at.y,nearest(size*pitch),nearest(8*(.25f*scale+.5625f)*bounded(opacity*2)),rainbow,lit);
    }
    if(opacity==1)for(unsigned j=0;j<light.count;j++){
        auto& ray=light.rays[j];
        float f=.5f-.5f*cosf(ray.age*6.2831853f);
        f=1-(1-f)*(1-f);
        Ink tint=add(hue(ray.hue,.075f*f),Ink(1057*nearest(1.16f*f)))&32767;
        if(!tint)continue;
        float len=ray.length*(.75f*f+.25f)*.5f*scale*pitch;
        float half=ray.width*(.5f*f+.5f)*.25f*scale*pitch;
        float co=cosf(ray.angle),si=sinf(ray.angle);
        int dx=nearest(len*co),dy=nearest(len*si),a=nearest(half*si),b=nearest(half*co);
        quad(at,{at.x+dx+a,at.y+dy-b},{at.x+dx-a,at.y+dy+b},at,
             [&](int x,int y){lit(x,y,tint);});
    }
    DotShape shape(spin,yaw,scale*pitch);
    Point p[16];
    for(int i=0;i<16;i++){
        auto q=shape.corner(i);
        p[i]={at.x+nearest(q.x),at.y-nearest(q.y)};
    }
    if(image){
        // Use the same projected 24-face stencil as the donor. UVs follow
        // the centre of Dot, independently of its spinning silhouette.
        constexpr int width=cards::PreviewSize;
        for(auto& face:dotFaces)for(unsigned q:face)
            spans(p[q&15],p[(q>>4)&15],p[(q>>8)&15],p[q>>12],[&](int y,int first,int last){
                int v=width/2+y-at.y;
                for(int x=first;x<last;++x){
                    int u=width/2+x-at.x;
                    set(x,y,unsigned(u)<width&&unsigned(v)<width?image[v*width+u]:Ink(32768));
                }
            });
        return;
    }
    // Same 24 faces and hue order as the 3DS Dot effect.
    int shade=32-nearest(8*opacity);
    auto edges=[&]{
        float f=.5f+.5f*sinf(clock*2);
        Ink rim=hue(light.hue,.175f*opacity*f*f*f);
        if(rim)for(int bit=1;bit<16;bit*=2)for(int i=0;i<16;i++)if(!(i&bit))
            line(p[i],p[i|bit],[&](int x,int y){lit(x,y,rim);});
    };
    if constexpr(large)if(scratch&&scale*pitch>56){
        // During the summon a dozen planes can cover the entire screen.
        // Merge each row before touching VRAM. Each colour contributes at
        // most 8, so all 24 planes fit in three bytes plus a layer count.
        auto& rows=scratch->span;
        uint8_t count[192]={};
        uint32_t colors[24];
        for(unsigned j=0;j<6;j++){
            Ink c=hue(light.hue+j,.2625f*opacity);
            uint32_t packed=(1u<<24)|(c&31)|((c&992)<<3)|((c&31744)<<6);
            for(unsigned k=0;k<4;k++){
                unsigned q=dotFaces[j][k],id=j*4+k;
                colors[id]=packed;
                spans(p[q&15],p[(q>>4)&15],p[(q>>8)&15],p[q>>12],[&](int y,int l,int r){
                    rows[y][count[y]++]={uint16_t(l|(id<<9)),uint16_t(r)};
                });
            }
        }
        // Repeat the exact 5-bit truncation of the small shape's shade pass.
        uint8_t dim[25][32];
        for(int k=0;k<32;k++){
            dim[0][k]=k;
            for(int j=1;j<=24;j++)dim[j][k]=dim[j-1][k]*shade>>5;
        }
        for(int y=0;y<192;y++)if(count[y]){
            uint32_t delta[257]={};
            for(int j=0;j<count[y];j++){
                Range r=rows[y][j];unsigned c=colors[r.left>>9];
                delta[r.left&511]+=c;delta[r.right]-=c;
            }
            uint32_t sum=0;
            Ink ink=0;
            const uint8_t* lut=dim[0];
            for(int x=0;x<256;x++){
                if(delta[x]){
                    sum+=delta[x];lut=dim[sum>>24];
                    unsigned r=sum&255,g=(sum>>8)&255,b=(sum>>16)&255;
                    ink=(r>31?31:r)|((g>31?31:g)<<5)|((b>31?31:b)<<10);
                }
                if(!sum)continue;
                Ink bg=get(x,y);
                set(x,y,add(ink,lut[bg&31]|(lut[(bg>>5)&31]<<5)|(lut[(bg>>10)&31]<<10)));
            }
        }
        edges();
        return;
    }
    for(int pass=0;pass<2;pass++){
        if(pass)edges();
        for(unsigned j=0;j<6;j++){
            Ink color=hue(light.hue+j,.2625f*opacity);
            for(unsigned q:dotFaces[j])
                quad(p[q&15],p[(q>>4)&15],p[(q>>8)&15],p[q>>12],[&](int x,int y){
                    Ink bg=get(x,y);
                    set(x,y,pass?add(bg,color):Ink(32768|fade(bg,shade)));
                });
        }
    }
}
}
