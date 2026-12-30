#pragma once
#include "format.hpp"
#include <string.h>

namespace bedroom {
enum Keys { JumpKey=1, Slow=2, Zoom=4, Restart=8, Right=16, Left=32, Up=64, Down=128 };
struct Session {
    Player player;
    int last=0,zoom=0;
    float elapsed=0;
    int dim=0;
    bool door() const { return player.clip==EnterDoor || player.clip==ExitDoor; }
    void reset(const Room& r) {
        player.reset(r);
        dim=0;
        elapsed=0;
    }
    void tick(const Room& r,int keys,bool canEnter=true,float lookX=0,float lookY=0) {
        const int pressed=keys&~last;
        last=keys;
        if(canEnter&&(pressed&Zoom)) zoom=(zoom+1)%ModeCount;
        if(pressed&Restart) {reset(r);return;}
        if(door()) {
            // Travel can switch rooms at full black before the exit clip advances.
            elapsed+=Tick;
            bool leaving=player.clip==EnterDoor;
            if(elapsed>=(leaving?1.25f:r.length(ExitDoor))) {
                player.pose(leaving?ExitDoor:Idle);
                elapsed=0;
                dim=leaving?16:0;
            } else {
                player.frameIndex=r.atTime(player.clip,elapsed);
                float t=bounded(elapsed/(leaving?1.25f:.9375f));
                dim=int(16.f*(leaving?t*t*t:1-t*t*t)+.5f);
            }
            return;
        }
        if(canEnter&&(pressed&Up)&&player.atDoor(r)&&player.clip!=Wakeup) {
            int index=player.door(r);
            player.reset(r);
            player.pos=r.doorway(index<0?0:unsigned(index));
            player.pose(EnterDoor);
            elapsed=0;
            return;
        }
        Input input;
        input.move=((keys&Right)!=0)-((keys&Left)!=0);
        if(canEnter&&(keys&Slow)) input.move*=.5f;
        input.jump=pressed&JumpKey;
        input.jumpHeld=keys&JumpKey;
        input.drop=input.jump&&(keys&Down);
        input.climb=((keys&Up)!=0)-((keys&Down)!=0);
        input.lookX=lookX;input.lookY=lookY;
        player.tick(r,input,Tick);
    }
    float soles() const {
        if(player.clip==Lower) return player.hoistTo.y-10.f/16;
        if(player.hanging>=0 || player.pulling()) return player.hoistTo.y-9.f/16;
        return player.pos.y;
    }
};

// Tables reference the pack in main RAM and outlive the session. No heap.
inline const Metadata& bind(Room& r,uint8_t* bytes) {
    auto& m=*reinterpret_cast<Metadata*>(bytes+images*Area*sizeof(Pixel));
    r.info=m.info; r.side=r.front();
    r.maxWidth=m.maxWidth; r.minimumY=m.minimumY;
    memcpy(r.views,m.views,sizeof m.views);
    r.doors.data=&m.door;
    r.platforms.data=reinterpret_cast<Platform*>(&m+1);
    gomez.cels.data=reinterpret_cast<GomezLibrary::Cel*>(r.platforms.data+r.info.platforms);
    gomez.pixels.data=reinterpret_cast<uint8_t*>(gomez.cels.data+m.celCount);
    memcpy(gomez.ranges[1],m.ranges,sizeof m.ranges);
    memcpy(gomez.duration[1],m.durations,sizeof m.durations);
    return m;
}
}
