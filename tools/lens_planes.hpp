#pragma once
#include "catalog.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <unordered_map>
#include <vector>

// An opaque region of one source plane can cover a face even when
// the picture is split into grass, doors and rock, or into many tiles
// with transparent borders. Test the entire swept cone from the eye
// to the actual ink bounds of the tile against a single plane.
namespace campaign::planes {
using std::max;
using std::min;
using std::vector;
using std::array;
using std::map;
using std::unordered_map;
struct PlaneCover {
    using Bits=array<uint16_t,16>;
    struct Plane {
        float z;
        int x0=65536,y0=65536,x1=-65536,y1=-65536;
        unordered_map<uint32_t,Bits> cells;
        static uint32_t key(int x,int y){return (unsigned(x)<<16)|unsigned(uint16_t(y));}
        void add(int x,int y,const Bits& ink){
            x0=min(x0,x);y0=min(y0,y);
            x1=max(x1,x+16);y1=max(y1,y+16);
            auto& target=cells[key(x>>4,y>>4)];
            for(int i=0;i<16;++i)target[i]|=ink[i];
        }
        bool solid(int x,int y,int u,int v)const{
            if(x<x0||y<y0||u>x1||v>y1)return false;
            for(int b=y>>4;b*16<v;++b)for(int a=x>>4;a*16<u;++a){
                auto i=cells.find(key(a,b));
                if(i==cells.end())return false;
                int first=max(x-a*16,0),last=min(u-a*16,16);
                unsigned mask=(1u<<last)-(1u<<first);
                for(int j=max(y-b*16,0);j<min(v-b*16,16);++j)
                    if((i->second[j]&mask)!=mask)return false;
            }
            return true;
        }
    };
    float eye[3];
    struct Extent { int x,y,u,v; };
    struct Bounds { Bits rows{};Extent full{16,16,0,0}; };
    const vector<Bounds>& ink;
    vector<Plane> planes[3][2];
    static vector<Bounds> bounds(const vector<Pattern>& textures){
        vector<Bounds> ink(textures.size());
        for(unsigned id=0;id<textures.size();++id){
            auto& t=ink[id];auto& r=t.full;
            const auto& pixels=textures[id].indices;
            for(int k=0;k<256;++k)if((pixels[k>>1]>>(4*(k&1)))&15){
                int x=k&15,y=k>>4;
                r.x=min(r.x,x);r.u=max(r.u,x+1);
                r.y=min(r.y,y);r.v=max(r.v,y+1);
                t.rows[y]|=1u<<x;
            }
        }
        return ink;
    }
    PlaneCover(const vector<Face>& faces,const vector<Bounds>& bounds,const int16_t* key):
            eye{key[0]*.25f,key[1]*.25f,key[2]*.25f},ink(bounds){
        map<int,unsigned> index[3][2];
        for(auto& f:faces){
            if(f.object&&f.object!=ClosedCascade)continue;
            int d=f.plane(),a=(d+1)%3,b=(d+2)%3;
            int z=f.center[d],x=f.center[a]-8,y=f.center[b]-8;
            float w=z-eye[d];
            // Keep the entire blocker beyond the clipping plane even
            // for a ray passing through a corner of the LCD.
            if(fabsf(w)<9||((x|y)&15))continue;
            if((f.axis&4)&&w>0)continue;
            if((f.axis&8)&&w<0)continue;
            auto& list=planes[d][w<0];
            auto fnd=index[d][w<0].emplace(z,list.size());
            if(fnd.second)list.emplace_back().z=fabsf(w);
            list[fnd.first->second].add(x,y,ink[f.texture].rows);
        }
        for(auto& axis:planes)for(auto& list:axis)
            sort(list.begin(),list.end(),[](auto& a,auto& b){return a.z<b.z;});
    }
    bool hidden(const Face& f)const{
        int d=f.plane(),a=(d+1)%3,b=(d+2)%3;
        float lo[3],hi[3];
        auto& r=ink[f.texture].full;
        if(r.x>=r.u||r.y>=r.v)return false;
        lo[d]=hi[d]=f.center[d];
        lo[a]=f.center[a]-8+r.x;hi[a]=f.center[a]-8+r.u;
        lo[b]=f.center[b]-8+r.y;hi[b]=f.center[b]-8+r.v;
        for(int k=0;k<3;++k){
            int u=(k+1)%3,v=(k+2)%3;
            bool neg=f.center[k]<eye[k];
            float front=neg?eye[k]-hi[k]:lo[k]-eye[k];
            if(front<=9)continue;
            float back=neg?eye[k]-lo[k]:hi[k]-eye[k];
            // Q6 key rounding, Q12 translation and the 0.1 unit
            // dolly can together displace the eye by two trixels.
            constexpr float radius=2.125f;
            float fi=1.f/(back-radius),bi=1.f/(front+radius);
            for(auto& p:planes[k][neg]){
                if(p.z+.5f>front)break;
                // The minimum and maximum fractions of the segment
                // reached at this depth, for every possible eye offset
                // and every corner of the target ink.
                float alpha=(p.z-radius)*fi,beta=(p.z+radius)*bi;
                // Allow a subtrixel guard and another pixel of angular
                // uncertainty, including fixed-point rasterization.
                float pad=.25f+p.z/144;
                auto lower=[&](int i){
                    float start=eye[i]-radius,step=lo[i]-start;
                    return floorf(start+step*(step>0?alpha:beta)-pad);
                };
                auto upper=[&](int i){
                    float start=eye[i]+radius,step=hi[i]-start;
                    return ceilf(start+step*(step<0?alpha:beta)+pad);
                };
                if(p.solid(int(lower(u)),int(lower(v)),int(upper(u)),int(upper(v))))return true;
            }
        }
        return false;
    }
    void mark(const vector<Face>& faces,vector<uint8_t>& order)const{
        for(unsigned j=0;j<faces.size();++j){
            int shift=(j&1)*4;
            int rank=(order[j>>1]>>shift)&15;
            // Keep nearby and directly observed details. Neither an
            // item nor a moving wall may be rejected using this cache.
            if(rank<2||rank>3||faces[j].object)continue;
            if(hidden(faces[j]))order[j>>1]|=4u<<shift;
        }
    }
};
}

