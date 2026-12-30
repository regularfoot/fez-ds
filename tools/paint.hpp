#pragma once
#include "format.hpp"
#include "packed.hpp"
#include <algorithm>
#include <array>
#include <vector>
#include <string>
#include <stdexcept>
#include <cstring>
#include <memory>

using namespace bedroom;
using namespace std;

static void require(bool valid,const char* why) {
    if(!valid) throw runtime_error(why);
}
using File=unique_ptr<FILE,decltype(&fclose)>;
static File openFile(const string& path,const char* mode) {
    File f(fopen(path.c_str(),mode),fclose);
    if(!f) throw runtime_error("Cannot open "+path);
    return f;
}
static Pixel rgb(int r,int g,int b) {
    return 0x8000 | (r>>3) | ((g>>3)<<5) | ((b>>3)<<10);
}
static unsigned spread(unsigned a) {
    return (a&1)|((a&2)<<1)|((a&4)<<2);
}
struct Point {
    double x,y,d,u,v,r,g,b;
};
struct Painter {
    const Room& room;
    vector<Vertex> v;
    vector<uint16_t> ix;
    vector<uint32_t> tex;
    vector<double> depth;
    vector<Pixel> canvas;
    int width,height;
    Painter(const Room& room,int w,int h) : room(room),depth(w*h),canvas(w*h),width(w),height(h) {}
    explicit Painter(const Room& room,FILE* mesh,FILE* atlas,int w=Width,int h=Height) :
        room(room), v(room.info.vertices),ix(room.info.indices+6*room.info.walls),
        tex(room.info.atlas*room.info.atlas),depth(w*h),canvas(w*h),width(w),height(h) {
        require(packed::mesh(mesh,room,v.data(),ix.data()),"Invalid house geometry");
        require(packed::read(atlas,tex.data(),tex.size()*4),"Invalid house atlas");
    }
    // Wall::faces also recovers the normal of a horizontal interior
    // decal from winding. Test the positive half space at export so the
    // DS and 3DS keep precisely the same side of each wall.
    bool frontWall(unsigned n)const{
        auto& wall=room.walls[n];
        auto index=ix.data()+room.info.indices+6*n;
        auto& a=v.at(*index);
        int k=wall.nx?0:wall.nz?2:1;
        require(!(wall.nx&&wall.nz),"Non-axial interior wall");
        Vec3 point{a.x/64.f,a.y/64.f,a.z/64.f};
        Vec3 delta{k==0?1.f:0.f,k==1?1.f:0.f,k==2?1.f:0.f};
        bool plus=wall.faces(v.data(),index,{point.x+delta.x,point.y+delta.y,point.z+delta.z});
        bool minus=wall.faces(v.data(),index,{point.x-delta.x,point.y-delta.y,point.z-delta.z});
        require(plus!=minus,"Wall has no facing side");
        return plus;
    }
    Point point(unsigned i,int scale) const {
        auto p=v.at(i);
        Vec3 w={p.x/64.f,p.y/64.f,p.z/64.f};
        auto f=room.info.focus;
        return {128.+scale*(room.across(w)-room.across(f)),96.+scale*(f.y-w.y),
                room.depth(w),p.u*(room.info.atlas/16384.),p.v*(room.info.atlas/16384.),
                p.r/255.,p.g/255.,p.b/255.};
    }
    uint32_t texel(int u,int t) const {
        int size=room.info.atlas;
        unsigned off=(t&~7)*size+(u&~7)*8+spread(u)+2*spread(t);
        return tex.at(off);
    }
    void triangle(Point a,Point b,Point c) {
        double det=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
        if(det==0) return;
        int x0=max(0,int(floor(min({a.x,b.x,c.x}))));
        int y0=max(0,int(floor(min({a.y,b.y,c.y}))));
        int x1=min(width,int(ceil(max({a.x,b.x,c.x}))));
        int y1=min(height,int(ceil(max({a.y,b.y,c.y}))));
        const int size=room.info.atlas;
        for(int y=y0;y<y1;++y) for(int x=x0;x<x1;++x) {
            double dx=x+.5-a.x,dy=y+.5-a.y;
            double j=(dx*(c.y-a.y)-dy*(c.x-a.x))/det;
            double k=(dy*(b.x-a.x)-dx*(b.y-a.y))/det;
            double i=1.-j-k;
            if(min({i,j,k})< -1e-8) continue;
            int pixel=y*width+x;
            double d=a.d*i+b.d*j+c.d*k;
            if(d+1e-7<depth[pixel]) continue;
            int u=clamp(int(a.u*i+b.u*j+c.u*k+1e-7),0,size-1);
            int t=clamp(int(a.v*i+b.v*j+c.v*k+1e-7),0,size-1);
            uint32_t col=texel(u,t);
            if((col&255)<128) continue;
            canvas[pixel]=rgb((col>>24)*(i*a.r+j*b.r+k*c.r)+.5,
                              ((col>>16)&255)*(i*a.g+j*b.g+k*c.g)+.5,
                              ((col>>8)&255)*(i*a.b+j*b.b+k*c.b)+.5);
            depth[pixel]=d;
        }
    }
    void draw(int scale) {
        fill(depth.begin(),depth.end(),-1e9);
        fill(canvas.begin(),canvas.end(),rgb(5,5,12));
        auto batch=[&](unsigned start,unsigned count,unsigned page) {
            auto get=[&](unsigned at){return point(page*PageSize+ix.at(at),scale);};
            for(unsigned n=start;n<start+count;n+=3)
                triangle(get(n),get(n+1),get(n+2));
        };
        for(unsigned n=0;n<room.info.batches;++n) {
            auto b=room.batches[n];
            require(b.object==Static,"Expected static bedroom");
            if(b.mask&(1u<<room.side)) batch(b.start,b.count,b.page);
        }
        for(unsigned n=0;n<room.info.walls;++n) {
            auto w=room.walls[n];
            if(room.depth({w.nx,0,w.nz})>0) batch(room.info.indices+6*n,6,0);
        }
    }
};
