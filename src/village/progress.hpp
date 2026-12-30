#pragma once
#include "travel.hpp"

namespace village {
// Only stable progress is serialized. Room pointers, interpolated poses,
// texture caches and temporary controller state are rebuilt on load.
struct Progress {
    unsigned signature,version,serial;
    uint16_t visited,flags,solved,anti;
    uint8_t collected,towerBits,chests,location,side,zoom,indoorZoom,fieldZoom;
    Vec3 pos,rewards[2];
    unsigned sun,clock,motionClock;
    uint8_t left,background,motion,surface;
    uint8_t scene,scriptPage,speaker,page;
    unsigned sceneAge,pot,check;
    unsigned gold()const{return (__builtin_popcount(collected)+__builtin_popcount(towerBits))/8;}
    unsigned checksum()const{
        auto bytes=reinterpret_cast<const uint8_t*>(this);
        unsigned a=1,b=0;
        for(unsigned j=0;j<sizeof(*this)-4;j++){a=(a+bytes[j])%65521;b=(b+a)%65521;}
        return a|(b<<16);
    }
    bool firstInterior()const{
        return location==House||(location>=School2D&&location<=Geezer2D);
    }
    bool valid()const{
        return signature==0x56445a46&&version==1&&check==checksum()&&
               ((location>=Village&&location<=Tower)||(firstInterior()&&(flags&4)))&&side<4&&
               zoom<ModeCount&&indoorZoom<ModeCount&&fieldZoom<ModeCount&&
               visited<512&&chests<4&&(!(flags&1)||chests||(flags&256))&&!(solved&~192)&&
               !(anti&~solved)&&sun<Day&&motion<=4&&scene<=Travel::Return&&
               pos.x>=-1&&pos.x<=90&&pos.y>=-1&&pos.y<=96&&pos.z>=-1&&pos.z<=90;
    }
    void capture(const Travel& g){
        visited=g.visited;solved=g.solved;anti=g.anti;collected=g.collected;
        towerBits=g.towerBits;chests=g.chests;
        flags=g.unlocked|(g.hasMap<<1)|(g.delivered<<2)|(g.mailRead<<3)|(g.met<<4)|
              (g.dotDone<<5)|(g.gateOpen<<6)|(g.towerSeen<<7)|(g.looseKey<<8)|((g.firstVisits>>1)<<9);
        rewards[0]=g.rewardPos[6];rewards[1]=g.rewardPos[7];
        zoom=g.zoom;indoorZoom=g.indoorZoom;fieldZoom=g.fieldZoom;
        sun=g.sun;clock=g.clock;
        // A camera move resumes at the page it was leading to. Save the
        // opening spiral at intervals, so long flights can also resume.
        scene=g.scene==Travel::Pan?Travel::Talk:g.scene;
        scriptPage=scene==Travel::Free?0:g.scriptPage;
        speaker=g.speaker+1;page=speaker?g.page:0;
        sceneAge=g.age;
        // The last free word in v1 is zero for old saves. Store resting
        // coordinates in trixels and leave transient motion out of EEPROM.
        auto& v=g.vase;
        if(!g.prologue())pot=0;
        else if(v.broken)pot=3u<<30;
        else if(v.phase==Handling::Holding)pot=2u<<30;
        else if(v.grounded&&!v.vx&&v.phase==Handling::None){
            auto trixel=[](float x){return unsigned(fminf(1023,fmaxf(0,x*16+.5f)));};
            pot=(1u<<30)|trixel(v.pos.x)|(trixel(v.pos.y)<<10)|(trixel(v.pos.z)<<20);
        }
        auto& p=g.player;
        if(!g.direction&&!g.door()&&p.grounded&&!p.freeFall&&p.climbing<0&&p.hanging<0&&!p.pulling()){
            location=g.room().info.location;side=g.room().side;pos=p.pos;left=p.left;
            motionClock=g.motionClock;motion=p.motion;surface=p.surface;background=p.background;
        }else if(location!=g.room().info.location){
            location=g.room().info.location;side=g.room().side;pos=p.pos;
            motionClock=g.motionClock;motion=background=0;
        }
    }
    // Only the infrequent restore path trades speed for a smaller
    // launcher. Keep SD access and the frame loop in ARM mode.
#if defined(FEZ_LAUNCHER) && defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os"),target("thumb")))
#endif
    bool restore(Travel& g,bool firstHome=false)const{
        if(!valid())return false;
        g.visited=visited;g.solved=solved;g.anti=anti;g.collected=collected;
        g.towerBits=towerBits;g.chests=chests;
        g.unlocked=flags&1;g.hasMap=flags&2;g.delivered=flags&4;g.mailRead=flags&8;
        g.met=flags&16;g.dotDone=flags&32;g.gateOpen=flags&64;g.towerSeen=flags&128;
        g.looseKey=flags&256;
        g.firstVisits=1|((flags>>8)&((1u<<PrologueHomes)-2));
        g.rewardPos[6]=rewards[0];g.rewardPos[7]=rewards[1];
        g.sun=sun;g.clock=clock;g.motionClock=motionClock;
        // The post-fez handoff has already loaded World. Carry the
        // journal across without opening the old 2D room or its script.
        if(firstHome){
            g.zoom=zoom;g.fieldZoom=fieldZoom;g.indoorZoom=indoorZoom;
            return true;
        }
        // Room indices and locations differ on either side of the reboot.
        // Look up the destination only after switching to the proper pack.
        unsigned street=firstInterior()?unsigned(Village):
            location==Tower||location==Village?unsigned(location):unsigned(World);
        g.changeLevel(street,0);
        if(g.mediaError)return false;
        if(location!=street){
            unsigned home=0,n=g.prologue()?PrologueHomes:Homes;
            while(home<n&&g.pack.rooms[home].info.location!=location)++home;
            if(home==n)return false;
            if(g.prologue()&&side!=g.pack.rooms[home].door.side)return false;
            g.enter(false,home);
        }
        auto& r=g.outside?g.world:g.house;
        r.side=side;
        auto& p=g.player;p.pose(Idle);p.pos=pos;p.left=left;p.background=background;
        p.motion=motion;p.surface=surface;p.grounded=true;
        g.selectBands();g.dim=0;g.zoom=zoom;g.fieldZoom=fieldZoom;g.indoorZoom=indoorZoom;
        g.elapsed=0;g.last=0;
        if(g.prologue()&&pot){
            auto& v=g.vase;
            switch(pot>>30){
                case 1:v.pos={(pot&1023)/16.f,((pot>>10)&1023)/16.f,((pot>>20)&1023)/16.f};break;
                case 2:v.phase=Handling::Holding;v.grounded=false;p.carrying=1;g.carryVase(0);break;
                case 3:v.broken=true;break;
            }
            if(g.flat())g.vaseContact();
        }
        if(!motion)g.markGround();
        g.centerView();
        const auto& script=g.pack.script;
        if(scene==Travel::Delivery&&g.flat()){
            g.startDelivery();
            while(g.scene==Travel::Delivery&&g.age<sceneAge){++g.age;g.deliver();}
        }else if(scene==Travel::Talk&&g.outside&&scriptPage<script.dotCount){
            g.scene=Travel::Talk;g.scriptPage=scriptPage;
            unsigned focus=g.line().focus;
            g.dotYaw=0;
            g.dotCenter=g.to=g.cameraPos=g.dot=focus?script.sights[focus-1]:g.anchor();
        }else if(scene==Travel::Spiral&&location==World){
            // Replay only the deterministic camera and Dot filters.
            // Their phase, size and rays depend on the clock at each
            // tick. Advancing at a single frozen age skips the close-up
            // and loses the part of the one-second hover already seen.
            unsigned limit=unsigned((g.descentDuration()+1.f)/Tick);
            unsigned ticks=sceneAge<limit?sceneAge:limit;
            g.clock=clock-ticks;
            g.startDot();
            while(g.age<ticks&&g.scene==Travel::Spiral){
                ++g.age;++g.clock;g.flight(0);
            }
            g.clock=clock;
        }else if(scene==Travel::Return&&g.outside&&!g.flat()){
            g.finishDot();
        }else if(g.flat()&&scene==Travel::Meeting&&scriptPage<script.elderCount){
            g.scene=Travel::Meeting;g.scriptPage=scriptPage;
            g.from=g.followPos;g.age=sceneAge;g.meetingView();
        }else if(g.flat()&&scene==Travel::Gift){
            g.scene=Travel::Gift;p.pose(LookUp);
        }else if(g.flat()&&scene==Travel::Reading){
            g.scene=Travel::Reading;g.age=g.revealTime();
        }else if(speaker&&speaker<=g.people()&&page<g.actor(speaker-1).pages){
            g.speaker=speaker-1;g.page=page;
        }
        return true;
    }
};
static_assert(sizeof(Progress)==96);
template<class Storage> struct Journal {
    Progress previous{};
    Storage storage;
    bool blocked=false;
    unsigned retry=0;
    // The animation has its own cadence. No change to the on-disk slots.
    unsigned notice=0,noticeClock=0;
    bool resume(Travel& g,bool firstHome=false){
        Progress a{},b{};
        storage.begin();
        bool first=storage.read(0,&a,sizeof a)&&a.valid();
        bool second=storage.read(1,&b,sizeof b)&&b.valid();
        if(!first&&!second){
            auto unknown=[](unsigned id){return id&&id!=0xffffffff&&id!=0x56445a46;};
            blocked=unknown(a.signature)||unknown(b.signature);
            g.saveError=blocked;return false;
        }
        previous=second&&(!first||int(b.serial-a.serial)>0)?b:a;
        if(!previous.restore(g,firstHome)){blocked=true;g.saveError=true;return false;}
        notice=previous.serial;noticeClock=previous.clock;
        return true;
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os"),target("thumb")))
#endif
    void update(Travel& g,bool force=false){
        if(force)retry=0;
        if(blocked||g.wakingRoom()||g.mediaError||g.approaching||g.approachingDoor>=0||
           g.player.clip==EnterDoor||g.look.active)return;
        if(retry){--retry;return;}
        Progress s=previous;
        s.capture(g);
        bool event=s.visited!=previous.visited||s.location!=previous.location||s.flags!=previous.flags||
            s.scene!=previous.scene||s.scriptPage!=previous.scriptPage||
            s.speaker!=previous.speaker||s.page!=previous.page||s.pot!=previous.pot||
            ((s.scene==Travel::Spiral||s.scene==Travel::Delivery)&&s.sceneAge>=previous.sceneAge+300)||
            s.collected!=previous.collected||s.towerBits!=previous.towerBits||s.chests!=previous.chests||
            s.solved!=previous.solved||s.anti!=previous.anti||s.zoom!=previous.zoom||s.side!=previous.side;
        bool moved=s.pos.x!=previous.pos.x||s.pos.y!=previous.pos.y||s.pos.z!=previous.pos.z;
        // Pushing moves Gomez with the trile while his own speed is zero.
        // Wait for both to settle before treating this as a stop.
        bool stopped=!g.player.speed&&!g.player.motion&&
            (!g.flat()||g.vase.broken||(g.vase.phase!=Handling::Pushing&&!g.vase.vx));
        if(!force&&!event&&!(moved&&g.player.grounded&&(stopped||g.clock-previous.clock>=150))&&
           g.clock-previous.clock<1800&&s.sun==(previous.sun+g.clock-previous.clock)%Day)return;
        s.signature=0x56445a46;s.version=1;++s.serial;s.check=s.checksum();
        unsigned slot=s.serial&1;
        Progress verify{};
        if(s.valid()&&storage.write(slot,&s,sizeof s)&&storage.read(slot,&verify,sizeof verify)&&
           verify.valid()&&verify.serial==s.serial&&verify.check==s.check){
            if(force||event||!previous.serial||g.saveError||s.clock-noticeClock>=1800){
                notice=s.serial;noticeClock=s.clock;
            }
            previous=s;g.saveError=false;
        }else{
            g.saveError=true;retry=180;
        }
    }
};
}
