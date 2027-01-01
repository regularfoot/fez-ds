#pragma once
#include "collectible.hpp"
// Software counterpart of ShardStream. Work in camera-relative 1/256
// units until the final conversion to the DS's 16 pixels per block.
#if defined(__arm__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
namespace reward {
using namespace fez;
enum class Prize { Assembly, Gold, Anti, Heart };
struct Vertex2 {
    int x,y;
    Vertex2 operator+(Vertex2 b)const{return {x+b.x,y+b.y};}
    Vertex2 operator-(Vertex2 b)const{return {x-b.x,y-b.y};}
    Vertex2 pixels()const{return {(x+8)>>4,(y+8)>>4};}
};
inline int rounded(float v){return int(v+(v>=0?.5f:-.5f));}
inline int coord(float x){
#ifdef FEZ_DS_SHARD
    return shardCoordinate(x);
#else
    return !(x<127.f)?32512:x<=-127.f?-32512:rounded(x*256);
#endif
}
struct View {
    Vec3 origin;
    int co,si;
    Vertex2 center;
    Vertex2 delta(Vec3 p)const{
        return {(co*coord(p.x)-si*coord(p.z)+2048)>>12,-coord(p.y)};
    }
    Vertex2 at(Vec3 p)const{
        return center+delta({p.x-origin.x,p.y-origin.y,p.z-origin.z});
    }
    // Project the three axes once. Each of the eight cells uses the
    // same basis, even while the player is turning behind the effect.
    struct Basis {
        Vertex2 d[3];
        int face[3];
        unsigned ink[3];
        Vertex2 point(int x,int y,int z)const{
            return {x*d[0].x+y*d[1].x+z*d[2].x,x*d[0].y+y*d[1].y+z*d[2].y};
        }
    };
    Basis axes(CubePose q,float half)const{
        Basis b;
        for(int i=0;i<3;i++){
            Vec3 v=q.rotate({i?0:half,i==1?half:0,i==2?half:0});
            b.d[i]=delta(v);
            bool front=si*v.x+co*v.z>=0;
            b.face[i]=front?1<<i:0;
            float light=front?v.y:-v.y;
            b.ink[i]=light>half*.35f?0xa7ff:light< -half*.35f?0x823f:0x831f;
        }
        return b;
    }
};
inline unsigned blend(unsigned a,unsigned b,unsigned t){
    unsigned rb=((a&0x7c1f)*(32-t)+(b&0x7c1f)*t+0x4010)>>5;
    unsigned g=((a&992)*(32-t)+(b&992)*t+512)>>5;
    return 0x8000|(rb&0x7c1f)|(g&992);
}
inline unsigned add(unsigned c,unsigned tint,unsigned weight){
    unsigned p=0x8000;
    for(int k=0;k<15;k+=5){
        unsigned n=((c>>k)&31)+((((tint>>k)&31)*weight+16)>>5);
        p|=(n>31?31:n)<<k;
    }
    return p;
}
#if defined(FEZ_FULL) && defined(__arm__)
#include "spark.inc"
#endif
// One pass per visible face. All inputs are in the same 256x192 view,
// including the village's wrapping bitmap.
template<class Paint> struct Canvas {
    Paint pixel;
    View view;
    void put(int x,int y,unsigned ink,int alpha)const{
        if(unsigned(x)>=256||unsigned(y)>=192)return;
        auto& dst=pixel(x,y);
        dst=alpha>=32?ink:blend(dst,ink,alpha);
    }
    void line(Vertex2 a,Vertex2 b,unsigned ink,int alpha=32)const{
        int sx=a.x<b.x?1:-1,sy=a.y<b.y?1:-1;
        int dx=sx*(b.x-a.x),dy=sy*(b.y-a.y),e=dx-dy;
        for(int n=dx>dy?dx:dy;n>=0;--n){
            put(a.x,a.y,ink,alpha);
            int k=e+e;
            if(k>=-dy){e-=dy;a.x+=sx;}
            if(k<= dx){e+=dx;a.y+=sy;}
        }
    }
    void face(Vertex2 a,Vertex2 b,Vertex2 c,Vertex2 d,unsigned color,int alpha,bool rays=false)const{
        Vertex2 p[]={a,b,c,d,a};
        int lo=a.y,hi=a.y;
        for(auto q:p){if(q.y<lo)lo=q.y;if(q.y>hi)hi=q.y;}
        int nx=0,ny=0;
        if(rays){
            int w=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
            if(!w)return;
            nx=(c.y-b.y)*alpha*1024/w;
            ny=(b.x-c.x)*alpha*1024/w;
        }
        if(lo<0)lo=0;
        if(hi>192)hi=192;
        for(int y=lo;y<hi;++y){
            int left=32767,right=-32768;
            for(int j=0;j<4;++j){
                auto m=p[j],n=p[j+1];
                if((y<m.y)==(y<n.y))continue;
                int x=m.x+(n.x-m.x)*(2*(y-m.y)+1)/(2*(n.y-m.y));
                if(x<left)left=x;
                if(x>right)right=x;
            }
            if(left<0)left=0;
            if(right>255)right=255;
            int t=1024*alpha+512-(left-a.x)*nx-(y-a.y)*ny;
            for(int x=left;x<=right;++x,t-=nx)if(t>=1024)put(x,y,color,t>>10);
        }
    }
    void cube(Vertex2 center,const View::Basis& basis,int alpha)const{
        Vertex2 v[8];
        for(int i=0;i<8;i++){
            auto p=basis.point(i&1?1:-1,i&2?1:-1,i&4?1:-1);
            v[i]=(center+p).pixels();
        }
        for(int i=0;i<3;i++){
            int k=basis.face[i],j=1<<((i+1)%3),l=1<<((i+2)%3);
            face(v[k],v[k|j],v[k|j|l],v[k|l],basis.ink[i],alpha);
            line(v[k],v[k|j],0xdbff,alpha);line(v[k],v[k|l],0xdbff,alpha);
        }
    }
    void receiver(const View::Basis& b,float angle,float zoom,unsigned rgb,int alpha)const{
        float s=.5f*fabsf(sinf(angle))/(zoom>=1?zoom:1);
        auto x=view.delta({s,0,0}),y=view.delta({0,s,0}),z=view.delta({0,0,s});
        int varying=rounded(alpha*(.05f+.2f*fabsf(cosf(3*angle))));
        for(int i=0;i<7;++i){
            // A 3DS wire is half a physical pixel wide. Adjacent boxes
            // share the inner segments. Blend each shared segment once.
            int a=((i==6?alpha:varying)+1)/2;
            if(!a)continue;
            Vertex2 shift=i<2?x:i<4?y:i<6?z:Vertex2{};
            auto o=i&1?view.center-shift:view.center+shift;
            for(int axis=0;axis<3;++axis){
                auto along=b.d[axis]+b.d[axis];
                auto u=b.d[(axis+1)%3]+b.d[(axis+1)%3];
                auto v=b.d[(axis+2)%3]+b.d[(axis+2)%3];
                for(int j=-1;j<=1;++j)for(int k=-1;k<=1;++k){
                    int weight=j&&k?a:(a+(!j&&!k?1:2))/(!j&&!k?2:4);
                    if(!weight)continue;
                    Vertex2 p={o.x+u.x*j+v.x*k,o.y+u.y*j+v.y*k};
                    line((p-along).pixels(),(p+along).pixels(),rgb,weight);
                }
            }
        }
    }
    void trail(const ShardFlight& bit,unsigned tint)const{
        if(bit.rings<2)return;
        // Six vertices per ring, shared by neighbouring quads. Quantize
        // only after adding both radial vectors. An eight-row stencil
        // bounds the stack even if a trail crosses the whole screen.
        struct Section {Vertex2 v[6];int t,lo,hi;};
        Section ring[ShardFlight::Capacity];
        int top=192,bottom=0;
        for(unsigned i=0;i<bit.rings;i++){
            const auto& r=bit.trail[i];
            auto& out=ring[i];
            out.t=rounded(bit.intensity(i)*32);out.lo=192;out.hi=0;
            auto p=view.at(r.at),a=view.delta(r.x),b=view.delta(r.y);
            int sx=(a.x*3547+2048)>>12,sy=(a.y*3547+2048)>>12;
            Vertex2 v[3]={b,{sx+b.x/2,sy+b.y/2},{sx-b.x/2,sy-b.y/2}};
            for(int j=0;j<6;++j){
                auto q=j<3?p+v[j]:p-v[j-3];
                out.v[j]=q.pixels();
                int y=out.v[j].y;
                if(y<out.lo)out.lo=y;
                if(y>out.hi)out.hi=y;
            }
            if(top>out.lo)top=out.lo;
            if(bottom<out.hi)bottom=out.hi;
        }
        if(top<0)top=0;
        if(bottom>192)bottom=192;
        for(int start=top;start<bottom;start+=8){
            uint32_t mask[8][8]{};
            for(unsigned i=1;i<bit.rings;i++){
                auto& a=ring[i-1];auto& b=ring[i];
                int low=a.lo<b.lo?a.lo:b.lo,high=a.hi>b.hi?a.hi:b.hi;
                if(low>=start+8||high<=start)continue;
                if(low<start)low=start;
                if(high>start+8)high=start+8;
                if(high>bottom)high=bottom;
                for(int j=0;j<6;j++){
                    int k=j==5?0:j+1;
                    Vertex2 p[]={a.v[j],b.v[j],b.v[k],a.v[k],a.v[j]};
                    int t[]={a.t,b.t,b.t,a.t,a.t};
                    for(int y=low;y<high;++y){
                        int l=32767,r=-32768,lt=0,rt=0;
                        for(int f=0;f<4;f++){
                            auto m=p[f],n=p[f+1];
                            if((y<m.y)==(y<n.y))continue;
                            int u=(2*(y-m.y)+1)*128/(n.y-m.y);
                            int x=m.x+(((n.x-m.x)*u+128)>>8);
                            int w=t[f]+(((t[f+1]-t[f])*u+128)>>8);
                            if(x<l){l=x;lt=w;}
                            if(x>r){r=x;rt=w;}
                        }
                        if(l>=r||l>=256||r<=0)continue;
                        int dx=(rt-lt)*256/(r-l),t0=lt*256+dx/2+128;
                        if(l<0){t0-=l*dx;l=0;}
                        if(r>256)r=256;
                        for(int x=l;x<r;++x,t0+=dx){
                            auto& row=mask[y-start][x>>5];
                            unsigned flag=1u<<(x&31);
                            if(row&flag)continue;
                            row|=flag;
                            auto& dst=pixel(x,y);
                            dst=add(dst,tint,t0>>8);
                        }
                    }
                }
            }
        }
    }
    void assembly(float elapsed,int width,Prize kind=Prize::Assembly,float spin=0)const{
        float time=2.4f+elapsed,r=bounded(.6f+elapsed*.25f);
        float s=r>.70710678f?r*r:r*.70710678f;
        float u=2*(1-s),yaw=s>.5f?-time*(1+4*u*u):2*(kind==Prize::Assembly?elapsed:spin);
        float power=bounded((s-.95f)*20);
#if !defined(FEZ_FULL) || !defined(__arm__)
        if(power>0){
            auto at=view.center.pixels();
            float span=width*(.55f-.05f*sinf(5*time))*power;
            for(int i=0;i<8;i++){
                float angle=i*float(M_PI/4)-time;
                Vertex2 a{at.x+rounded(span*sinf(angle)),at.y+rounded(span*cosf(angle))};
                angle+=float(M_PI/8);
                Vertex2 b{at.x+rounded(span*sinf(angle)),at.y+rounded(span*cosf(angle))};
                face(at,a,b,at,0xafff,rounded(power*22),true);
            }
        }
#endif
        // The large prize uses Y(yaw), X(-atan(sqrt(2))), Y(-pi/4).
        constexpr float a=.45970084f,b=.88807383f;
        float l=yaw*.5f+.39269908f,rh=yaw*.5f-.39269908f;
        auto prize=CubePose{-a*cosf(l),b*sinf(rh),a*sinf(l),b*cosf(rh)};
        auto basis=view.axes(prize,.5f);
        if(kind==Prize::Anti||kind==Prize::Heart){
            // Preserve the three face intensities of the gold model.
            for(auto& ink:basis.ink){
                bool light=ink==0xa7ff,dark=ink==0x823f;
                ink=kind==Prize::Anti?(light?0xfebd:dark?0xc409:0xf8d5)
                           :(light?0xce5f:dark?0xa413:0xac9f);
            }
        }
#if defined(FEZ_FULL) && defined(__arm__)
        Spark::draw(view,basis,time,power,width);
#else
        cube(view.center,basis,32);
#endif
    }
    template<class Scene>__attribute__((noinline)) void draw(const Scene& g,float zoom,int width)const{
        if(g.assembling){assembly(g.effectTime,width);return;}
        const auto& c=g.collector;
        auto pose=CubePose::receiver(c.angle);
        int alpha=rounded(32*c.opacity());
        auto water=g.room().info.liquid;
        if(alpha){
            auto b=view.axes(pose,.25f);
            for(unsigned i=0;i<(g.receivedBits()&7);i++)
                cube(view.at(pose.slot(view.origin,i)),b,alpha);
        }
        for(unsigned j=0;j<c.flying;j++){
            auto& bit=c.flight[j];
            auto p=bit.rings?bit.trail[bit.rings-1].at:bit.origin;
            float t=bit.step();
            cube(view.at(mix(p,pose.slot(p,bit.slot),t)),view.axes(pose.approach(t),.25f),32);
        }
        unsigned rgb=water==Lava?0x801f:water==Sewer?0xcbbau:0xffff;
        if(alpha)receiver(view.axes(pose,.25f),c.angle,zoom,rgb,alpha);
        for(unsigned j=0;j<c.flying;j++)trail(c.flight[j],rgb==0xffff?0xb39f:rgb);
    }
};
template<class Scene,class Paint>
void draw(const Scene& g,View view,float zoom,int width,Paint pixel){
    Canvas<Paint>{pixel,view}.draw(g,zoom,width);
}
}
#if defined(__arm__) && !defined(__clang__)
#pragma GCC pop_options
#endif
