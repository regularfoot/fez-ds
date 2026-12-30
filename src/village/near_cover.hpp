#pragma once
#include <stdint.h>

#if defined(__arm__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#pragma GCC target ("thumb")
#endif
namespace glasses {
// An opaque rectangle casts a pyramid of shadow behind it. The eye is
// stationary during a turn, apart from the 0.1 block optical offset.
// Intersect the pyramids for the entire eye orbit, once on entry. Work
// in 1/256 block relative to the rounded target, just like VTX_16.
template<unsigned Cap,bool Merge=false>struct CoverList {
    // The target may be off by half a trixel. The furthest corner of
    // the near plane relative to it is sqrt(.15^2+.243^2+.182^2) < .34.
    // Leave room for both the rounding and the hardware matrix.
    static constexpr int Orbit=36,Inset=8,Minimum=112,Maximum=1024,Capacity=Cap;
    struct Wall {
        int16_t edge[4],depth,axis;
        int score;
    };
    Wall walls[Capacity];
    unsigned count=0;
    void include(int d,int z,int u0,int u1,int v0,int v1){
        int p=z<0?-z:z;
        if(p<Minimum||p>Maximum||u1-u0<96||v1-v0<96||
           u0>2*p||-u1>2*p||v0>2*p||-v1>2*p)return;
        // Prefer broad panels close to the eye. A missed candidate
        // costs a draw, never the loss of a visible surface.
        // Two coplanar opaque panels with an entire common side form
        // another rectangle. Joining them before eroding the outline
        // removes false gaps at shared edges, including through a jamb.
        // Never bridge an opening or fill the notch of an L-shaped wall.
        if constexpr(Merge){
            unsigned next=0;
            while(next<count){
                unsigned j=next++;
                auto& w=walls[j];
                if(w.axis!=d||w.depth!=z)continue;
                int x0=w.edge[0]-Inset,x1=Inset-w.edge[1];
                int y0=w.edge[2]-Inset,y1=Inset-w.edge[3];
                if(x0<=u0&&u1<=x1&&y0<=v0&&v1<=y1)return;
                if(x0==u0&&x1==u1&&y0<=v1&&y1>=v0){
                    if(y0<v0)v0=y0;
                    if(y1>v1)v1=y1;
                }else if(y0==v0&&y1==v1&&x0<=u1&&x1>=u0){
                    if(x0<u0)u0=x0;
                    if(x1>u1)u1=x1;
                }else if(!(u0<=x0&&u1>=x1&&v0<=y0&&v1>=y1))continue;
                --count;
                for(unsigned k=j;k<count;k++)walls[k]=walls[k+1];
                next=0;
            }
        }
        int gap=(u0>0?u0:u1<0?-u1:0)+(v0>0?v0:v1<0?-v1:0);
        int score=p+2*gap;
        unsigned i=0;
        while(i<count&&walls[i].score<=score)++i;
        if(i==Capacity)return;
        if(count<Capacity)++count;
        for(unsigned j=count-1;j>i;--j)walls[j]=walls[j-1];
        walls[i]={{int16_t(u0+Inset),int16_t(Inset-u1),int16_t(v0+Inset),int16_t(Inset-v1)},
                  int16_t(z),int16_t(d),score};
    }
    template<class T>bool hidden(const T* c,int axis)const{
        for(unsigned i=0;i<count;++i){
            const auto& w=walls[i];
            int d=w.axis,p=w.depth;
            int z=p<0?-c[d]:c[d];
            if(p<0)p=-p;
            int r=d==axis?0:128;
            if(z-r<=p+Inset)continue;
            // At distance Z behind the panel the low edge L grows
            // by (L-eyeX)*Z/(p-eyeZ). Choose the worst eye and the
            // worst corner of the entire back quad for each side.
            int a=d==2?0:d+1;
            int j=0;
            for(;j<4;++j){
                if(j==2)a=3-a-d;
                int low=w.edge[j],s=low+Orbit;
                int x=((j&1)?-c[a]:c[a])-(a==axis?0:128);
                int bias=s<0?-1:1;
                if((x-low)*(p-bias*Orbit)<s*(z-p+bias*r))break;
            }
            if(j==4)return true;
        }
        return false;
    }
};
using NearCover=CoverList<12>;
}
#if defined(__arm__) && !defined(__clang__)
#pragma GCC pop_options
#endif
