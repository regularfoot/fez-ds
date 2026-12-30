#pragma once
#include "catalog.hpp"
namespace campaign {
// Where the edge of a vertical wall touches an opaque floor the DS
// can accept both surfaces at the same depth. Reject a buried face
// only if the entire footprint back to the moving eye is solid.
struct FloorCover {
    int x,z,plane;
    const int* eye;
    uint32_t rows[32];
    static bool floor(const Face& f){
        return !f.object&&(f.axis&11)==1&&f.axis>=16;
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os")))
#endif
    bool begin(const Face* faces,unsigned n,const int* p){
        eye=p;
        x=(p[0]>>4)-16;z=(p[2]>>4)-16;
        plane=p[1]-65;
        for(unsigned j=0;j<n;++j){
            auto& f=faces[j];
            if(f.center[1]<=plane||f.center[1]>p[1]-7||!floor(f))continue;
            int a=(f.center[0]>>4)-x,b=(f.center[2]>>4)-z;
            if(unsigned(16-a)<unsigned(f.axis>>10)&&unsigned(16-b)<((f.axis>>4)&63u))plane=f.center[1];
        }
        if(plane==p[1]-65)return false;
        memset(rows,0,sizeof rows);
        for(unsigned j=0;j<n;++j){
            auto& f=faces[j];
            if(f.center[1]!=plane||!floor(f))continue;
            int a=(f.center[0]>>4)-x,b=(f.center[2]>>4)-z;
            int end=a+(f.axis>>10),bottom=b+((f.axis>>4)&63);
            if(a<0)a=0;
            if(end>32)end=32;
            if(a>=end)continue;
            unsigned mask=(~0u<<a)&(~0u>>(32-end));
            if(b<0)b=0;
            for(;b<32&&b<bottom;++b)rows[b]|=mask;
        }
        return true;
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os")))
#endif
    bool hidden(const Face& f)const{
        int d=f.plane();
        if(f.object||f.center[1]+(d==1?1:8)>plane)return false;
        auto interval=[&](int k,int base,int& lo,int& hi){
            int r=d==k?0:8;
            int a=f.center[k]-r,b=f.center[k]+r-1;
            lo=((a<eye[k]-3?a:eye[k]-3)>>4)-base;
            hi=((b>eye[k]+3?b:eye[k]+3)>>4)-base;
            return lo>=0&&hi<32;
        };
        int a,b,start,end;
        if(!interval(0,x,a,b)||!interval(2,z,start,end))return false;
        unsigned mask=(~0u<<a)&(~0u>>(31-b));
        for(int j=start;j<=end;++j)if((rows[j]&mask)!=mask)return false;
        return true;
    }
};
}

