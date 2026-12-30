#pragma once
#include "scope_order.hpp"
#ifdef FEZ_FULL
#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
#endif
namespace campaign {
// The DS may round the last texel of a thin rail through the top
// cap when both the near and far sides are submitted. Prove coverage
// in the transformed mesh, before merging or assigning depth bins.
// The view is stationary. Work in units of 1/256 block throughout.
struct BeamCover {
    // Limit the proof to nearby rectangles. An incomplete list can
    // miss a shortcut but never supplies a surface that is not there.
    // The target is rounded to half a trixel and the eye moves by
    // 0.1 block. Allow another two units for the Q12 matrix. Keep
    // the blocker beyond the 0.25 block clip plane with extra margin.
    static constexpr int Limit=384,Orbit=36,Near=68;
    static constexpr unsigned Hidden=4096;
    struct Panel {
        int16_t lo[3],hi[3];
        uint16_t axis,id;
        bool covers(int d,int a,int b)const{return lo[d]<=a&&hi[d]>=b;}
        // A 4-bit palette uses index zero for transparency. Fold the
        // eight nibbles of a word into a row of eight occupancy bits.
        static unsigned rowBits(unsigned v){
            v|=v>>2;
            v=(v|(v>>1))&0x11111111u;
            v=(v|(v>>3))&0x03030303u;
            v=(v|(v>>6))&0x000f000fu;
            return (v|(v>>12))&255u;
        }
        bool read(const Face& f,const Pattern& tex,bool box=false){
            auto words=reinterpret_cast<const uint32_t*>(tex.indices);
            unsigned used=0;
            int y0=0,y1=0;
            for(int y=0;y<16;++y){
                unsigned a=words[2*y],b=words[2*y+1];
                if(!(a|b))continue;
                unsigned row=rowBits(a)|(rowBits(b)<<8);
                if(!used){used=row;y0=y;}
                else if(box)used|=row;
                else if(row!=used||y1!=y)return false;
                y1=y+1;
            }
            if(!used)return false;
            int x0=__builtin_ctz(used),x1=32-__builtin_clz(used);
            if(!box&&used!=(1u<<x1)-(1u<<x0))return false;
            int d=f.plane(),a=(d+1)%3,b=(d+2)%3;
            axis=d;
            lo[d]=hi[d]=f.center[d];
            lo[a]=f.center[a]+x0*16-128;hi[a]=f.center[a]+x1*16-128;
            lo[b]=f.center[b]+y0*16-128;hi[b]=f.center[b]+y1*16-128;
            return true;
        }
    };
    Panel rectangles[2*Limit];
    unsigned size;
    bool hidden(const Panel& back)const{
        int d=back.axis,x=back.lo[d];
        if(d==1||(x>=-Orbit&&x<=Orbit))return false;
        int sign=x<0?1:-1;
        int end=Orbit;
        bool side=false;
        // A ray to the interior of this patch first enters the prism
        // through a nearer parallel face or one of its two side walls.
        // On each lateral axis either the entire orbit is inside or the
        // nearer edge must be an opaque wall beyond the near clip plane.
        for(int i=1;i<=2;++i){
            int a=d+i;if(a>=3)a-=3;
            int b=3-a-d;
            if(back.covers(a,-Orbit,Orbit))continue;
            int at=back.lo[a]>Orbit+Near?back.lo[a]:back.hi[a]<-Orbit-Near?back.hi[a]:0;
            if(!at)return false;
            int span=sign*x;
            for(unsigned k=0;k<size;++k){
                auto& edge=rectangles[k];
                if(edge.axis!=a||edge.lo[a]!=at||!edge.covers(d,x,x)||
                   !edge.covers(b,back.lo[b],back.hi[b]))continue;
                int extent=sign<0?-edge.lo[d]:edge.hi[d];
                if(extent>span)span=extent;
            }
            if(span<=sign*x)return false;
            if(span<end)end=span;
            side=true;
        }
        // On the narrow end of a bar the other opaque faces can reach
        // beyond the eye. In that case the end behind us is irrelevant.
        if(side&&end==Orbit)return true;
        for(unsigned j=0;j<size;++j){
            auto& front=rectangles[j];
            if(front.axis!=d)continue;
            int z=sign*front.lo[d];
            if(z<=sign*x||z>end||z>=-Near-Orbit)continue;
            int t=2-d;
            if(front.covers(1,back.lo[1],back.hi[1])&&
               front.covers(t,back.lo[t],back.hi[t]))return true;
        }
        return false;
    }
    // A solid bounding box would hide gaps between planks. Split the
    // 16x16 alpha mask into disjoint, fully opaque horizontal patches.
    void patches(const Face& f,const Pattern& tex){
        auto words=reinterpret_cast<const uint32_t*>(tex.indices);
        unsigned rows[16];
        for(unsigned j=0;j<16;++j)
            rows[j]=Panel::rowBits(words[2*j])|(Panel::rowBits(words[2*j+1])<<8);
        for(unsigned j=0;j<16;++j)while(rows[j]){
            if(size==Limit)return;
            unsigned begin=__builtin_ctz(rows[j]),end=begin+__builtin_ctz(~(rows[j]>>begin));
            unsigned mask=(1u<<end)-(1u<<begin);
            unsigned last=j;
            while(last<16&&(rows[last]&mask)==mask)rows[last++]^=mask;
            auto& p=rectangles[size++];
            p.id=0;p.axis=1;p.lo[1]=p.hi[1]=f.center[1];
            p.lo[0]=f.center[0]-128+j*16;p.hi[0]=f.center[0]-128+last*16;
            p.lo[2]=f.center[2]-128+begin*16;p.hi[2]=f.center[2]-128+end*16;
        }
    }
    // Coalesce only abutting rectangles with identical transverse
    // spans. The same test combines adjoining risers one trixel high.
    void floors(){
        unsigned n=0;
        for(unsigned j=0;j<size;++j){
            auto a=rectangles[j];
            if(a.lo[1]>-144)continue;
            for(unsigned k=0;k<n;){
                auto& b=rectangles[k];
                if(a.axis==b.axis&&a.lo[1]==b.lo[1]){
                    int u=a.lo[2]==b.lo[2]&&a.hi[2]==b.hi[2]?0:2;
                    int r=2-u;
                    if(a.lo[r]==b.lo[r]&&a.hi[r]==b.hi[r]&&
                       a.lo[u]<=b.hi[u]&&b.lo[u]<=a.hi[u]){
                        if(a.lo[u]>b.lo[u])a.lo[u]=b.lo[u];
                        if(a.hi[u]<b.hi[u])a.hi[u]=b.hi[u];
                        rectangles[k]=rectangles[--n];k=0;continue;
                    }
                }
                ++k;
            }
            rectangles[n++]=a;
        }
        size=n;
    }
    // Depth is positive downwards. Project the entire footprint to a
    // higher step, admitting every eye in the small camera orbit. Round
    // away from the footprint and never shrink an outside endpoint.
    struct Footprint {int x0,x1,z0,z1;};
    static int expand(int edge,int step,int depth){
        return edge+(edge<Orbit?((Orbit-edge)*step+depth-Orbit-1)/(depth-Orbit):0);
    }
    static Footprint toFloor(Footprint box,int level,int depth){
        return {-expand(-box.x0,depth-level,depth), expand(box.x1,depth-level,depth),
                -expand(-box.z0,depth-level,depth), expand(box.z1,depth-level,depth)};
    }
    static unsigned rim(const Face& f,const Pattern& tex){
        auto words=reinterpret_cast<const uint32_t*>(tex.indices);
        if(f.plane()==2)return Panel::rowBits(words[30])|(Panel::rowBits(words[31])<<8);
        unsigned mask=0;
        for(int i=0;i<16;++i)if(words[2*i+1]>>28)mask|=1u<<i;
        return mask;
    }
    void sides(const Face& f,const Pattern& tex){
        int d=f.plane(),a=2-d,x=f.center[d],y=f.center[1]+128,z=f.center[a]-128;
        unsigned bits=rim(f,tex);
        while(bits&&size<2*Limit){
            int i=__builtin_ctz(bits),end=i+__builtin_ctz(~(bits>>i));
            auto& p=rectangles[size++];
            p.axis=d;p.id=0;p.lo[1]=p.hi[1]=y;p.lo[d]=p.hi[d]=x;
            p.lo[a]=z+16*i;p.hi[a]=z+16*end;
            bits&=~((1u<<end)-1);
        }
    }
    // For the single trixel between neighbouring levels, a ray that
    // crosses a continuous vertical lip is already blocked. Require
    // coverage of the full transverse span, including the orbit margin.
    Footprint through(Footprint a,int level,int upper)const{
        auto b=toFloor(a,upper,level);
        for(unsigned j=0;j<size;++j){
            auto& p=rectangles[j];
            if(p.lo[1]!=-upper)continue;
            if(p.axis==0&&p.covers(2,b.z0,b.z1)){
                int x=p.lo[0];
                if(a.x0>=x&&a.x1>x&&b.x0<x)b.x0=x;
                if(a.x1<=x&&a.x0<x&&b.x1>x)b.x1=x;
            }
            if(p.axis==2&&p.covers(0,b.x0,b.x1)){
                int z=p.lo[2];
                if(a.z0>=z&&a.z1>z&&b.z0<z)b.z0=z;
                if(a.z1<=z&&a.z0<z&&b.z1>z)b.z1=z;
            }
        }
        return b;
    }
    // Subtract the horizontal patches. A remainder must be covered on
    // the next level. Running out of subdivisions keeps the original face.
    bool covered(Footprint a,int level,int upper,unsigned start,int left)const{
        if(!left)return false;
        for(unsigned j=start;j<size;++j){
            auto& p=rectangles[j];
            if(p.axis!=1||p.lo[1]!=-level||p.hi[0]<=a.x0||p.lo[0]>=a.x1||p.hi[2]<=a.z0||p.lo[2]>=a.z1)continue;
            if(p.lo[0]>a.x0){
                if(!covered({a.x0,p.lo[0],a.z0,a.z1},level,upper,j+1,left-1))return false;
                a.x0=p.lo[0];
            }
            if(p.hi[0]<a.x1){
                if(!covered({p.hi[0],a.x1,a.z0,a.z1},level,upper,j+1,left-1))return false;
                a.x1=p.hi[0];
            }
            if(p.lo[2]>a.z0&&!covered({a.x0,a.x1,a.z0,p.lo[2]},level,upper,j+1,left-1))return false;
            if(p.hi[2]<a.z1&&!covered({a.x0,a.x1,p.hi[2],a.z1},level,upper,j+1,left-1))return false;
            return true;
        }
        return upper&&covered(through(a,level,upper),upper,0,0,left-1);
    }
    // Check each occupied run of the top row separately. Rays to lower
    // rows pass the level one trixel down first. 144/256 leaves room for
    // the orbit and the longest corner ray to the near plane.
    bool onSteps(const Face& f,const Pattern& tex,const Panel& b)const{
        int d=b.axis,u=2-d,a=f.center[u]-128,x=f.center[d],y=-f.center[1]-128;
        if(y<144)return false;
        if(-b.hi[1]==y){
            int start=16;
            for(int j=0;j<=16;++j){
                int k=d?240+j:16*j+15;
                if(j<16&&((tex.indices[k/2]>>((k&1)*4))&15)){
                    if(start==16)start=j;
                }else if(start!=16){
                    int l=a+start*16,r=a+j*16;
                    Footprint box=d?Footprint{l,r,x,x}:Footprint{x,x,l,r};
                    if(!covered(through(box,y+16,y),y,0,0,8))return false;
                    start=16;
                }
            }
        }
        Footprint box={b.lo[0],b.hi[0],b.lo[2],b.hi[2]};
        int depth=-b.lo[1];
        return depth<=y+16||covered(toFloor(box,y+16,depth),y+16,y,0,8);
    }
    unsigned trim(Face* faces,unsigned n,const Pattern* atlas,const PartialAtlas& partial,unsigned* cuts){
        size=0;
        for(unsigned j=0;j<n&&size<Limit;++j){
            if(!(j&4095))ScopeOrder::service();
            auto& f=faces[j];
            if(f.plane()!=1||f.object||f.facing()||f.tilesU()!=1||f.tilesV()!=1||
               f.center[1]>-144||f.center[1]<-768||unsigned(f.center[0]+1024)>2048||
               unsigned(f.center[2]+1024)>2048)continue;
            auto tex=partial.get(atlas,f.texture);
            if(tex)patches(f,*tex);
        }
        if(!size)return n;
        for(unsigned i=0;i<n&&size<2*Limit;++i){
            if(!(i&4095))ScopeOrder::service();
            auto& f=faces[i];
            if(f.plane()==1||f.object||f.facing()||f.tilesU()!=1||f.tilesV()!=1||f.center[1]>-272||
               unsigned(f.center[0]+1024)>2048||unsigned(f.center[2]+1024)>2048||f.center[1]<-768)continue;
            if(auto tex=partial.get(atlas,f.texture))sides(f,*tex);
        }
        floors();
        unsigned kept=0,i=0;
        for(int k=0;k<ScopeOrder::Groups;++k){
            for(;i<cuts[k];++i){
                auto& f=faces[i];
                if(!(i&4095))ScopeOrder::service();
                if(f.plane()!=1&&!f.object&&!f.facing()&&f.tilesU()==1&&f.tilesV()==1&&f.center[1]<=-16&&
                   unsigned(f.center[0]+1024)<=2048&&unsigned(f.center[2]+1024)<=2048&&f.center[1]>=-768){
                    Panel back;
                    auto tex=partial.get(atlas,f.texture);
                    if(tex&&back.read(f,*tex,true)&&onSteps(f,*tex,back))continue;
                }
                if(kept!=i)faces[kept]=f;
                ++kept;
            }
            cuts[k]=kept;
        }
        return kept;
    }
    unsigned filter(Face* faces,unsigned n,const Pattern* atlas,const PartialAtlas& partial,
                    uint8_t* order,uint8_t* guide){
        size=0;
        for(unsigned i=0;i<n&&size<Limit;++i){
            if(!(i&2047))ScopeOrder::service();
            auto& f=faces[i];
            if(f.object||f.facing()||unsigned(f.center[0]+1024)>2048||
               unsigned(f.center[2]+1024)>2048||unsigned(f.center[1]+768)>1536)continue;
            auto tex=partial.get(atlas,f.texture);
            if(!tex||!rectangles[size].read(f,*tex))continue;
            rectangles[size++].id=i;
        }
        // The source flags were consumed by load(). Bit 12 is free
        // until ScopeOrder starts. Keep both grade arrays in step.
        unsigned drop=0;
        for(unsigned i=0;i<size;++i){
            if(!(i&63))ScopeOrder::service();
            if(hidden(rectangles[i])){
                faces[rectangles[i].id].axis|=Hidden;
                ++drop;
            }
        }
        if(!drop)return n;
        unsigned kept=0;
        for(unsigned i=0;i<n;++i){
            if(!(i&2047))ScopeOrder::service();
            if(faces[i].axis&Hidden)continue;
            if(i==kept){++kept;continue;}
            if(order)order[kept]=order[i];
            if(guide)guide[kept]=guide[i];
            faces[kept++]=faces[i];
        }
        return kept;
    }
};
}
#ifdef FEZ_FULL
#pragma GCC pop_options
#endif
