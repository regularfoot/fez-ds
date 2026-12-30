#pragma once
#include <stdint.h>
#include "../village/panels.hpp"
#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
namespace bag {
using Pixel=uint16_t;
constexpr Pixel ink(unsigned c){return 32768|((c>>19)&31)|((c>>6)&992)|((c<<7)&31744);}
constexpr Pixel White=65535;
struct State {
    unsigned count[4],face,spot,keys,bits,hearts;
    const uint8_t *maps,*art;
    bool inspect=false,book=false;
    int side=0,leaf=0;
    unsigned frame=0;
    float angle=0,flip=0;
    unsigned item()const{return face==1?maps[spot]:art[spot];}
    bool selected()const{return (face==1||face==2)&&spot<count[face];}
};
// The two visible sides share a 128-square scratch page. Project columns
// at their own depth to keep verticals straight throughout a quarter turn.
struct Cube {
    Pixel *out,*face,*pic;
    void box(int x,int y,int w,int h,Pixel color){
        for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)face[j*128+i]=color;
    }
    void frame(int x,int y,int n,Pixel c){
        box(x,y,n,1,c);box(x,y+n-1,n,1,c);box(x,y,1,n,c);box(x+n-1,y,1,n,c);
    }
    template<class Read> void makeSide(unsigned id,const State& v,Read read){
        // MenuCube's two six-by-six trays omit the four central slots.
        auto side=cards::lookup(id==3&&!v.count[3]?unsigned(cards::Cover):cards::Sides+id);
        box(0,0,128,128,0x8000);
        cards::read(side,[&](unsigned off,Pixel* p,unsigned n){
            for(unsigned i=0;i<n;++i)if(p[i])face[off+i]=p[i];
        });
        if(id==0||id==3){
            if(!v.count[id])return;
            cards::read(cards::lookup(cards::Pieces+unsigned(id==3)),[&](unsigned off,Pixel* p,unsigned n){
                for(unsigned j=0;j<v.count[id]&&j<32;++j){
                    unsigned k=j;
                    if(k>=14)k+=2;
                    if(k>=20)k+=2;
                    int x=30+(k%6)*12,y=30+(k/6)*12;
                    for(unsigned i=0;i<n;i++)if(p[i])face[(y+(off+i)/8)*128+x+(off+i)%8]=p[i];
                }
            });
        }else{
            int w=id==1?3:2,step=id==1?28:40;
            for(int j=0;j<w*w;j++){
                int x=64-w*step/2+(j%w)*step,y=64-w*step/2+(j/w)*step;
                if(id==v.face&&unsigned(j)==v.spot){
                    frame(x,y,step,White);
                    frame(x-1,y-1,step+2,ink(0xbcbcbc));
                }
                if(unsigned(j)>=v.count[id])continue;
                read(id==1?2*v.maps[j]:34+144*v.art[j]+13,pic);
                int n=step-4;
                for(int b=0;b<n;b++)for(int a=0;a<n;a++){
                    Pixel p=pic[(b*64/n)*64+a*64/n];
                    if(p)face[(y+2+b)*128+x+2+a]=p;
                }
            }
        }
    }
    void project(float co,float si){
        int x0=0;
        for(int i=0;i<=128;i++){
            float u=float(i-64),z=64*co-u*si;
            float scale=370.f/(370.f-z);
            int x1=128+int((u*co+64*si)*scale);
            int h=int(scale*64+.5f);
            if(i&&x1>x0){
                int step=(64<<16)/h;
                for(int x=x0;x<x1;x++){
                    if(unsigned(x)>=256)continue;
                    int at=x+(102-h)*256,f=0;
                    for(int j=0;j<2*h;j++,at+=256,f+=step)
                        out[at]=face[(f>>16)*128+i-1];
                }
            }
            x0=x1;
        }
    }
    void show(int cx,int w,int h,bool back=false){
        if(w<1||h<1)return;
        int dx=65536*64/w,dy=65536*64/h;
        for(int y=0;y<h;y++)for(int x=0;x<w;x++){
            int u=(x*dx)>>16;
            auto p=pic[((y*dy)>>16)*64+(back?63-u:u)];
            if(p)out[(96-h/2+y)*256+cx-w/2+x]=p;
        }
    }
    template<class Read> void paint(const State& v,Read read){
        cards::sheet(cards::Stars,out);
        if(!v.inspect){
            int a=int(v.angle);if(float(a)>v.angle)--a;
            float q=(v.angle-a)*1.570796327f;
            float c=cosf(q),s=cosf(1.570796327f-q);
            if(c>.16f){makeSide(a&3,v,read);project(c,-s);}
            if(s>.16f){makeSide((a+1)&3,v,read);project(s,c);}
        }else if(v.face==1){
            int k=int(v.flip);if(float(k)>v.flip)--k;
            float f=v.flip-k;
            bool reverse=f>.5f;
            float c=cosf(3.14159265f*(reverse?1-f:f));
            read(2*v.item()+((k+reverse)&1),pic);show(128,2+int(178*c),180);
        }else if(v.book){
            box(0,0,128,128,ink(0xffefb5));
            for(int y=0;y<132;y++)for(int x=0;x<256;x++)
                out[(y+30)*256+x]=(x==127||x==128)?ink(0x806339):ink(0xf9e4ac);
            if(v.leaf>1){read(19+(v.leaf-2)*2,pic);show(64,126,126);}
            if(v.leaf>0&&v.leaf<9){read(18+(v.leaf-1)*2,pic);show(192,126,126);}
        }else{read(v.frame,pic);show(128,186,186);}
    }
};
}
#pragma GCC pop_options
