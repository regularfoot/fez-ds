#pragma once
#include "travel.hpp"

namespace village {
// Both renderers consume the same textured surfaces. A point is in
// 1/256 units, so a single trixel spans 16 units in the DS vertex stream.
struct Prize {
    struct Point {int x,y,z;};
    struct Quad {
        Point v[4];
        unsigned pixels;
        int size,left,right;
        bool paper;
    };
    static Point rotate(Point p,Axis yaw) {
        return {yaw.u(p.x,-p.z),p.y,yaw.d(-p.x,p.z)};
    }
    static Point offset(Vec3 pos,Point p) {
        return {int(pos.x*256)+p.x,int(pos.y*256)+p.y,int(pos.z*256)+p.z};
    }
    template<class Emit> static void cube(const Travel& g,const Item& item,Emit& emit) {
        const auto& p=g.pack;
        const bool gold=item.kind==GoldBit;
        int size=gold?8:16;
        Vec3 pos=g.floating(item);
        int yaw=int((g.clock*5674u)>>12),roll=0;
        if(gold) {
            // GoldPose has a short tumble at the end of each 4*pi cycle.
            unsigned phase=((g.clock*14185u+(item.variant>>2)*3643806u)>>12)&511;
            yaw=(int(item.variant&3)-2)*64;
            if(phase>448)yaw=roll=-int(phase);
        }
        auto turn=p.spin[yaw&255],spin=p.spin[roll&255];
        for(int face=0;face<6;face++) {
            Quad q{};
            q.size=size;q.right=size;
            q.pixels=(gold?p.goldFaces:p.antiFaces)+face*size*size*2;
            int d=face%3;
            for(int j=0;j<4;j++){
                int a[3];
                a[d]=face>=3?size*8:-size*8;
                a[(d+1)%3]=(j==1||j==2)?size*8:-size*8;
                a[(d+2)%3]=j>=2?size*8:-size*8;
                Point v={a[0],a[1],a[2]};
                if(gold)v={spin.u(v.x,v.y),spin.d(v.x,v.y),v.z};
                else {
                    v=rotate(v,p.spin[224]);
                    constexpr Axis tilt{2365,-3344};
                    v={v.x,tilt.u(v.y,v.z),tilt.d(v.y,v.z)};
                }
                q.v[j]=offset(pos,rotate(v,turn));
            }
            emit(q,face<3?-1:1);
        }
    }
    template<class Emit> static void draw(const Travel& g,Emit emit) {
        for(int j=0;j<8;j++)if(g.visibleBit(j))cube(g,g.pack.bits[j],emit);
        if(g.rewardVisible())cube(g,g.interior().reward,emit);
        if(!g.paperVisible())return;
        // The three folds share their edges. These are the projected
        // isometric corners of foldedMap before the global Y rotation.
        constexpr Point corners[4][2]={{{-89,60,247},{-89,-253,25}},{{-34,137,139},{-34,-176,-83}},
                                      {{34,176,83},{34,-137,-139}},{{89,253,-25},{89,-60,-247}}};
        constexpr int edges[]={0,24,40,64};
        auto pos=g.floating(g.pack.paper);
        auto turn=g.pack.spin[(-(g.clock*5674u>>12))&255];
        for(int i=0;i<3;i++){
            Quad q{};
            q.paper=true;q.pixels=g.pack.pagesOfMap;q.size=64;
            q.left=edges[i];q.right=edges[i+1];
            for(int j=0;j<4;j++)q.v[j]=offset(pos,rotate(corners[i+(j==1||j==2)][j>>1],turn));
            emit(q,0);
        }
    }
};
}
