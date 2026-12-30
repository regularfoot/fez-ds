#pragma once
#include "../village/panels.hpp"
// Both halves of the cartridge use the same orthographic projection and
// the same 3DS map positions. Scratch belongs to the inactive scene.
#if defined(__arm__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#pragma GCC target ("thumb")
#endif
namespace roads {
using namespace fez;
using Ink=uint16_t;
constexpr unsigned Limit=160,LocalCount=12;
constexpr Ink White=0xffff,Grey=0xbdef,Gold=0x9b7f;
inline bool load(unsigned id,void* dest,unsigned width,unsigned rows){
    auto d=cards::lookup(id);
    return d.w==width&&d.h==rows&&cards::read(d,[&](unsigned at,Ink* src,unsigned n){
        memcpy(static_cast<uint8_t*>(dest)+at*2,src,n*2);
    });
}
struct Point {
    int x,y;
    Point operator+(Point b)const{return {x+b.x,y+b.y};}
    Point operator-(Point b)const{return {x-b.x,y-b.y};}
};
struct Chart {
    Ink* p;
    Ink* photos;
    const MapNode* nodes;
    unsigned count;
    enum {Hidden,Border,Visited,Complete};
    enum Marker {Portal=1,SmallPortal=2,Treasure=4,Locked=8,Cube=16,Fragments=32,Secret=64};
    static constexpr unsigned Strip=600,Detail=4096;
    static constexpr unsigned space(unsigned n){return n*256+Strip+Detail;}
    uint8_t status[Limit]{},symbols[Limit]{};
    unsigned at=~0u;
    bool local=false;
    Ink* icons()const{return photos+256*count;}
    Ink* detail()const{return icons()+Strip;}
    bool begin(bool district){
        at=~0u;local=district;
        if(!count||count>(local?LocalCount:Limit))return false;
        memset(status,0,sizeof status);memset(symbols,0,sizeof symbols);
        return load(local?cards::DistrictPhotos:cards::Photos,photos,256,count)&&
               load(cards::MapSymbols,icons(),10,60);
    }
    void progress(const Game& g){
        for(unsigned i=0;i<count;++i){
            if(!g.nodeVisited(i))continue;
            status[i]=g.complete(i)?Complete:Visited;
            auto& n=nodes[i];
            unsigned id=n.level;
            auto& room=g.levels[id];
            unsigned chests=n.chests,bits=n.bits,cubes=n.cubes,locks=n.locks;
            for(unsigned k=0;k<room.info.items;++k)if(g.progress.collected[id]&(1u<<k)){
                auto kind=room.items[k].kind;
                if(kind==Chest&&chests)--chests;
                if(kind==GoldBit&&bits)--bits;
                if(kind==WholeCube&&cubes)--cubes;
            }
            unsigned solved=__builtin_popcount(g.progress.solved[id]);
            for(unsigned k=0;k<room.info.portals;++k)if(g.progress.unlocked[id]&(1u<<k)){
                auto& d=room.doors[k];
                if(d.key())locks=locks>d.tiles()?locks-d.tiles():0;
                else if(d.lock)++solved;
            }
            symbols[i]=(n.warp?Portal:0)|(n.lesser?SmallPortal:0)|(chests?Treasure:0)|
                       (locks?Locked:0)|(cubes?Cube:0)|(bits?Fragments:0)|(n.secrets>solved?Secret:0);
        }
        reveal();
    }
    // Local records encode the visit mask at y, fragments at w and
    // unkeyed exits at h. No access to unloaded village data in the tower.
    template<class T> void district(const T& g){
        for(unsigned i=1;i<count;++i){
            auto& n=nodes[i];
            unsigned id=n.level;
            if(n.y&&!(n.y&g.visited))continue;
            unsigned bits=id==Tower?g.towerBits:g.collected;
            bool solved=id==World?g.gateOpen:bool(n.y&g.solved);
            unsigned missing=(n.chests&&!(g.chests&(id==World?1:2))?Treasure:0)|
                (n.locks&&!g.unlocked?Locked:0)|((n.w&bits)!=n.w?Fragments:0)|
                (n.secrets&&!solved?Secret:0);
            symbols[i]=missing;
            status[i]=missing||(g.visited&n.h)!=n.h||(id==Boiler&&!g.hasMap)||
                      (n.y&&n.secrets&&!(g.anti&n.y))?Visited:Complete;
        }
        reveal();
    }
    void markers(unsigned flags,Point pos){
        static const uint8_t row[]={0,8,15,21,30,39,50,60};
        for(unsigned i=0;i<7;i++)if(flags&(1u<<i)){
            for(int j=row[i];j<row[i+1];++j,++pos.y)if(unsigned(pos.y)<192){
                for(int x=0;x<10;++x)if(unsigned(pos.x+x)<256){
                    Ink ink=icons()[10*j+x];
                    if(ink)p[pos.y*256+pos.x+x]=ink;
                }
            }
            ++pos.y;
        }
    }
    void reveal(){
        for(unsigned i=1;i<count;i++){
            unsigned j=nodes[i].parent;
            if(j>=count)continue;
            if(status[i]>=Visited&&!status[j])status[j]=Border;
            if(status[j]>=Visited&&!status[i])status[i]=Border;
        }
    }
    void line(Point a,Point b,Ink color){
        if((a.x<0&&b.x<0)||(a.y<0&&b.y<0)||(a.x>=256&&b.x>=256)||(a.y>=192&&b.y>=192))return;
        int dx=b.x-a.x,dy=b.y-a.y;
        int sx=dx<0?-1:1,sy=dy<0?-1:1;
        dx*=sx;dy*=sy;
        int e=dx-dy;
        for(;;){
            if(unsigned(a.x)<256&&unsigned(a.y)<192)p[a.y*256+a.x]=color;
            if(a.x==b.x&&a.y==b.y)return;
            int k=2*e;
            if(k>-dy){e-=dy;a.x+=sx;}
            if(k<dx){e+=dx;a.y+=sy;}
        }
    }
    // Rasterise the three camera-facing parallelograms without perspective
    // division or a depth buffer. The atlas is read once on entry.
    void face(Point a,Point u,Point v,const Ink* source,unsigned bits){
        Point b=a+u,c=a+v,d=b+v;
        int det=u.x*v.y-v.x*u.y;
        if(!det)return;
        int lo=a.x,hi=a.x,top=a.y,bottom=a.y;
        Point corners[3]={b,c,d};
        for(auto q:corners){
            if(q.x<lo)lo=q.x;
            if(q.x>hi)hi=q.x;
            if(q.y<top)top=q.y;
            if(q.y>bottom)bottom=q.y;
        }
        if(lo<0)lo=0;
        if(hi>256)hi=256;
        if(top<0)top=0;
        if(bottom>192)bottom=192;
        if(lo>=hi||top>=bottom)return;
        int sign=det<0?-1:1;
        unsigned limit=2*det*sign,inv=(1u<<28)/limit;
        for(int y=top;y<bottom;y++){
            int dx=2*(lo-a.x)+1,dy=2*(y-a.y)+1;
            int s=(dx*v.y-dy*v.x)*sign,t=(dy*u.x-dx*u.y)*sign;
            for(int x=lo;x<hi;x++,s+=2*v.y*sign,t-=2*u.y*sign)
                if(unsigned(s)<limit&&unsigned(t)<limit)
                    p[y*256+x]=source[(s*inv>>(28-bits))+((t*inv>>(28-bits))<<bits)];
        }
    }
    void draw(const Navigation& nav,unsigned cursor){
        cards::stars(p);
        float angle=nav.yaw()*1.570796327f;
        float co=cosf(angle),si=sinf(angle),ct=cosf(nav.tilt),st=sinf(nav.tilt);
        float zoom=(128+128*nav.appear())/nav.zoom;
        auto nearest=[](float v){return int(v+(v>=0?.5f:-.5f));};
        auto project=[&](float x,float y,float z){
            return Point{int(nearest(zoom*(co*x-si*z))),int(nearest(zoom*((si*x+co*z)*st-ct*y)))};
        };
        Point centers[Limit];
        float depth[Limit];
        uint8_t order[Limit];
        unsigned used=0;
        for(unsigned i=0;i<count;i++)if(status[i]){
            Vec3 a=nodes[i].pos;
            float x=a.x-nav.center.x,y=a.y-nav.center.y,z=a.z-nav.center.z;
            centers[i]=Point{128,96}+project(x,y,z);
            depth[i]=(si*x+co*z)*ct+y*st;
            unsigned j=used++;
            while(j&&depth[order[j-1]]>depth[i]){order[j]=order[j-1];--j;}
            order[j]=i;
        }
        for(unsigned i=1;i<count;i++)if(status[i]){
            unsigned j=nodes[i].parent;
            if(j>=count||!status[j]||(status[i]<Visited&&status[j]<Visited))continue;
            Vec3 a=nodes[i].pos,b=nodes[j].pos;
            float x=(b.x-a.x)*.5f,y=(b.y-a.y)*.5f,z=(b.z-a.z)*.5f;
            Point h=fabsf(y)>=fmaxf(fabsf(x),fabsf(z))?project(0,y,0):
                    fabsf(x)>fabsf(z)?project(x,0,0):project(0,0,z);
            Point m=centers[i]+h,n=centers[j]-h;
            Ink ink=status[i]>=Visited&&status[j]>=Visited?0xf7bd:Grey;
            line(centers[i],m,ink);line(m,n,ink);line(n,centers[j],ink);
        }
        for(unsigned k=0;k<used;k++){
            unsigned i=order[k];Point c=centers[i];
            float h=nodes[i].size*.5f;
            unsigned r=unsigned(zoom*h*2+5);
            if(unsigned(c.x+r)>=256+2*r||unsigned(c.y+r)>=192+2*r)continue;
            auto corners=[&](Point* dst){
                for(int l=0;l<8;l++)dst[l]=c+project(l&1?h:-h,l&2?h:-h,l&4?h:-h);
            };
            Point q[8];
            if(status[i]>=Visited){
                corners(q);
                const Ink* tile=photos+i*256;
                unsigned bits=4;
                if(i==cursor){
                    unsigned id=local?nodes[i].x:i;
                    if(at!=id)at=load(cards::Node+id,detail(),64,64)?id:~0u;
                    if(at==id){tile=detail();bits=6;}
                }
                auto paint=[&](int a,int b,int d){face(q[a],q[b]-q[a],q[d]-q[a],tile,bits);};
                if(co>=0)paint(6,7,4);else paint(3,2,1);
                if(si>=0)paint(7,3,5);else paint(2,6,0);
                if(st>=0)paint(2,3,6);else paint(4,5,0);
            }
            if(i==cursor)h+=(1.2f+.8f*cosf(nav.time*4))/zoom;
            corners(q);
            Ink color=status[i]==Complete?Gold:status[i]==Visited?White:Grey;
            // Do not draw the back edges through a visited room.
            int far=(si<0?1:0)|(st<0?2:0)|(co<0?4:0);
            for(int bit=1;bit<8;bit*=2)for(int j=0;j<8;j++)if(!(j&bit)){
                if(status[i]>=Visited&&(j==far||(j|bit)==far))continue;
                line(q[j],q[j|bit],color);
            }
        }
        if(cursor<count&&status[cursor]>=Visited&&symbols[cursor]){
            float side=zoom*nodes[cursor].size;
            markers(symbols[cursor],centers[cursor]+Point{nearest(side*.57f)+2,-nearest(side*.55f)});
        }
    }
};
}
#if defined(__arm__) && !defined(__clang__)
#pragma GCC pop_options
#endif
