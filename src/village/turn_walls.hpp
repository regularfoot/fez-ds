#pragma once
#include "near_cover.hpp"
namespace glasses {
// The camera pivots 0.1 units behind the player's head. An opaque jamb
// that hides a face when looking straight ahead may reveal it on a turn.
// Choose a likely occluder per face once. Be conservative again at draw
// time, using the optical origin of this particular frame.
struct TurnWalls {
    static constexpr int Capacity=24;
    using List=CoverList<Capacity,true>;
    using Wall=List::Wall;
    Wall fixed[Capacity],current[Capacity];
    unsigned count;
    int offset[3];

    template<int orbit,int extent=128> static bool blocked(const Wall& w,const int* xyz,int axis){
        int d=w.axis,p=w.depth;
        int z=p<0?-xyz[d]:xyz[d];
        if(p<0)p=-p;
        int r=d==axis?0:d==2?128:extent;
        if(z-r<=p+8)return false;
        int a=d==2?0:d+1;
        for(int j=0;j<4;++j){
            if(j==2)a=3-a-d;
            int edge=w.edge[j],s=edge+orbit;
            int x=((j&1)?-xyz[a]:xyz[a])-(a==axis?0:a==2?128:extent);
            int bias=s<0?-1:1;
            if((x-edge)*(p-bias*orbit)<s*(z-p+bias*r))return false;
        }
        return true;
    }
    // A generous search only selects a candidate. It never removes a face.
    unsigned choose(const int* center,int axis)const{
        unsigned pick=0;
        for(unsigned j=0;j<count;j++){
            if(!blocked<-36>(fixed[j],center,axis))continue;
            if(blocked<0>(fixed[j],center,axis))return j+1;
            if(!pick)pick=j+1;
        }
        return pick;
    }
    void aim(const int* back){
        if(!count)return;
        for(int k=0;k<3;k++)offset[k]=(back[k]+8)>>4;
        for(unsigned j=0;j<count;j++){
            auto& w=current[j];w=fixed[j];
            w.depth-=offset[w.axis];
            for(int i=0;i<4;i++){
                int delta=offset[(w.axis+1+i/2)%3];
                w.edge[i]+=((i&1)?delta:-delta)-(NearCover::Inset-4);
            }
        }
    }
    // A rotating square fits in a box of radius 128*sqrt(2).
    // Include the rounding of the transformed centre and optical origin.
    // Blade rotation only affects X and Y. Z stays exactly on the
    // original plane, or within 128 units of its original centre.
    bool rotorHidden(unsigned id,int x,int y,int z,int axis)const{
        int relative[]={x*16-offset[0],y*16-offset[1],z*16-offset[2]};
        return blocked<0,192>(current[id-1],relative,axis==2?2:3);
    }
    bool hidden(unsigned id,int x,int y,int z,int axis)const{
        int relative[]={x*16-offset[0],y*16-offset[1],z*16-offset[2]};
        return blocked<0>(current[id-1],relative,axis);
    }
};
}
