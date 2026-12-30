#pragma once
#include "world.hpp"
#include "collectible.hpp"
namespace campaign {
// Coordinates on disk are in sixteenths of a block. Keep extra precision
// until the final screen projection so neighbouring squares share edges.
struct Basis {
    static constexpr int One=4096;
    int row[3][3],offset[3];
    int apply(int i,const int16_t* p)const{
        auto a=row[i];return a[0]*p[0]+a[1]*p[1]+a[2]*p[2]+offset[i];
    }
    void identity(){
        memset(this,0,sizeof *this);
        for(int i=0;i<3;i++)row[i][i]=One;
    }
    void rotate(int axis,float radians){
        if(!radians)return;
        int a=(axis+1)%3,b=(axis+2)%3;
        int c=int(roundf(One*cosf(radians))),s=int(roundf(One*sinf(radians)));
        for(int i=0;i<3;i++){
            int u=row[a][i],v=row[b][i];
            row[a][i]=(u*c-v*s+2048)>>12;
            row[b][i]=(u*s+v*c+2048)>>12;
        }
    }
    void around(Vec3 pivot,Vec3 shift){
        float origin[]={pivot.x,pivot.y,pivot.z},delta[]={shift.x,shift.y,shift.z};
        for(int i=0;i<3;i++){
            float v=One*(origin[i]+delta[i]);
            for(int j=0;j<3;j++)v-=row[i][j]*origin[j];
            offset[i]=int(roundf(16*v));
        }
    }
    void project(float co,float si,int left,int top){
        int c=int(roundf(One*co)),s=int(roundf(One*si));
        for(int j=0;j<3;j++){
            int a=row[0][j],b=row[2][j];
            row[0][j]=(c*a-s*b+2048)>>12;
            row[1][j]=-row[1][j];
            row[2][j]=(s*a+c*b+2048)>>12;
        }
        int x=offset[0],z=offset[2];
        offset[0]=int(roundf(co*x-si*z))-left*One;
        offset[1]=-offset[1]-top*One;
        offset[2]=int(roundf(si*x+co*z));
    }
};
struct ObjectPose {
    Vec3 pivot{},displacement{},angle{};
    float localY=0;
    bool visible=true;
    bool rotated()const{return visible&&(angle.x||angle.y||angle.z||localY);}
    Basis matrix()const{
        Basis b;b.identity();
        b.rotate(1,localY);b.rotate(2,angle.z);b.rotate(0,angle.x);b.rotate(1,angle.y);
        b.around(pivot,displacement);
        return b;
    }
    ObjectPose(const Game& g,unsigned obj){
        if(!obj)return;
        auto& r=g.room();
        constexpr float quarter=float(M_PI/2);
        if(obj>=FindBegin){
            unsigned i=obj-FindBegin;
            visible=false;
            if(i>=r.info.items||i>=FindCount||g.fade>=1)return;
            auto& item=r.items[i];
            auto& show=g.puzzle.exhibits[i];
            bool spawning=show.active()&&show.phase!=Game::Appearance::Replace;
            if(!g.available(i)&&!spawning)return;
            if(!g.turning()&&item.looseGold()&&!(item.side&(1u<<r.side)))return;
            displacement=spawning?((g.puzzle.moved&(1u<<i))?g.puzzle.positions[i]:r.itemPos(i))
                                 :g.floatingItem(i);
            visible=true;
            if(item.kind==GoldBit){
                auto pose=GoldPose::at(g.clock,item.variant);
                angle.y=pose.yaw;angle.z=pose.roll;
            }else{
                angle.y=spawning?0:2*g.collector.time;
                if(item.kind!=SmallKey){
                    localY=-.7853981634f;
                    angle.x=-.9553166181f;
                }
            }
        }else if(obj>=Dynamic){
            unsigned id=obj-Dynamic;
            if(id>=r.bodyCount){visible=false;return;}
            auto& m=g.machines.poses[id];auto& b=r.bodies[id];
            visible=!m.hidden&&(b.actor!=LightningPlatform||g.machines.lightning>0);
            displacement=m.displacement;angle=m.angle;pivot=b.pivot;
            if(b.actor==Bell)pivot.y+=3.5f;
        }else if(obj<=r.info.portals){
            unsigned j=obj-1;auto& door=r.doors[j];
            if(door.gate())displacement=g.gateOffset(j);
            else if(g.unlocked(j))visible=false;
            else if(g.effect==Reward::OpeningDoor&&j==g.portal){
                visible=g.effectTime<2.25f;
                float t=g.doorSwing();angle.y=t*quarter;
                pivot=Room::unproject(door.side,door.center(),0,door.gateDepth());
                displacement=r.point(.20710678f*sinf(2*angle.y)-.1875f*t,0,-1.125f*t);
            }
        }else if(obj==ClosedCascade&&r.cascade.data){
            visible=g.waterfall<0;
        }else if(obj==Windmill){
            pivot=g.location==Village?Vec3{16,30.875f,22.8125f}:Vec3{28,32.875f,35.8125f};
            angle.z=-g.elapsed*float(.16*M_PI);
        }else if(obj==LesserGate){
            pivot=r.gateOrigin;
            const auto& w=g.warp;
            auto at=w.origin(pivot,false);
            displacement={at.x-pivot.x,at.y-pivot.y,at.z-pivot.z};
            if(w.angle||w.raised){
                localY=-float(w.side)*quarter;angle={w.rise()*quarter,w.angle-localY,0};
            }
        }else if(obj>=Moving&&obj<Moving+r.info.motions){
            displacement.y=r.offsets[obj-Moving+1];
        }else if(obj>=Lid&&obj<Lid+r.info.items){
            unsigned k=obj-Lid;
            float t=g.taken(k)?1:g.effect==Reward::Chest&&g.acquired==k?g.lidStep():0;
            if(t>0){
                auto& item=r.items[k];pivot=item.pos;
                angle.y=item.side*quarter;localY=-angle.y;angle.x=-t*float(.75*M_PI);
                displacement=Room::unproject(item.side,0,.25f*sinf(t*float(1.5*M_PI)),-1.375f*t);
            }
        }
    }
};
}
