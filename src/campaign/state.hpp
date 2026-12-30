#pragma once
#include "world.hpp"
#include "bridge.hpp"
#ifdef FEZ_FULL
#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
#endif
namespace campaign {
// Plus starts in the same house as a new save. The glasses are awarded
// later, as the elder finishes the ceremony (Act::Yay).
inline bool hasGlasses(const Game& g){
    return g.glasses()&&(g.history.global&WorldHistory::FirstPerson)&&g.fez;
}
// Convert the first district's compact bit order to the original scene and
// item indices. In particular a QR code has only one reward across rooms.
inline void arrive(Game& g,const Transfer& v){
    g.newGame();
    g.fez=g.dotDone=g.metElder=g.mailRead=true;
    auto& p=g.progress;
    p.hints|=1u<<WorldMap;
    p.visit(House);p.visit(Village);p.visit(World);p.visit(Tower);
    p.unlocked[World]=v.visited|(1u<<9)|(v.unlocked?128:0);
    if(v.key)p.collected[Village]=1;
    p.collected[Tower]=v.towerBits;
    unsigned bit=0;
    for(int k=-1;k<9;k++){
        unsigned id=k<0?unsigned(World):g.levels[World].doors[k].target;
        if(k>=0&&(v.visited&(1u<<k)))p.visit(id);
        auto& r=g.levels[id];
        for(unsigned j=0;j<r.info.items;j++){
            auto& item=r.items[j];
            bool got=false;
            if(item.kind==GoldBit)got=v.collected&(1u<<bit++);
            if(item.kind==Chest)got=v.chests&(k<0?1:2);
            if(item.actor()==AntiCube&&k>=0){
                got=v.anti&(1u<<k);
                if(v.solved&(1u<<k))p.solved[id]|=1u<<j;
                if(got)g.markAliases(id,j);
            }
            if(item.kind==TreasureMap)got=v.paper;
            if(got)p.collected[id]|=1u<<j;
        }
    }
    g.recount();
    g.location=Tower;g.entry=0;g.reset();
    g.sun.hour=v.sun/815.f;
    auto& r=g.room();r.side=r.doors[1].side;
    g.player.pos=r.point(r.doors[1].center(),r.doors[1].bottom,r.doors[1].gateDepth()+1.125f);g.player.pose(Idle);g.player.grounded=true;
    g.markGround();g.camera=g.player.pos;g.camera.y+=1.5f;
    g.gates[1].close=1;g.gates[1].motion=.001f;
}
inline void elderVisit(Game& g,const Transfer& v){
    g.newGame();
    g.location=Village;g.entry=0;g.reset();
    g.room().side=v.side;
    g.progress.visit(Village);
    g.sun.hour=v.sun/815.f;
    g.player.pos=v.position;g.player.grounded=true;g.player.pose(LookUp);
    g.markGround();g.camera=g.player.pos;g.camera.y+=1.5f;
    g.mailRead=true;g.enter(Act::Meeting);g.enter(Act::Warp);
    // Both banks use the same seeded sky. Reuse each band's phase and
    // parallax instead of reintroducing a new cloud arrangement at t=0.
    auto& clouds=g.air.clouds;
    if(v.skyHeight&&clouds.masks){
        for(int i=0;i<3;i++){
            int16_t phase=int16_t((v.ticks*(32-12*i))>>4);
            clouds.bands[i].angle=phase*(-6.28318530718f/65536);
            clouds.bands[i].y=g.story.hexa.y-2-v.skyHeight*(4-i)*.2f;
        }
        auto& r=g.room();
        clouds.tick(.2f,r.info.width,r.info.depth,r.across(g.story.hexa),g.story.hexa.y,
                    r.info.width,g.drawAngle(),false);
    }
}

template<class Driver>struct Log {
    Save last{};
    unsigned generation=0,revision=0,retry=0;
    // Visual feedback only. The alternating journal still records safe
    // positions every 2.5 seconds and verifies each write immediately.
    unsigned notice=0;
    float noticeTime=0;
    bool warning=false;
    Driver driver;
    bool resume(Game& g){
        // The journal staging buffer is only live within a single call.
        // Keeping it on the ARM9 stack leaves the overlay RAM for rendering.
        Record record{};
        driver.begin();
        Save s{};
        unsigned best=0;
        for(unsigned slot=2;slot<=14;slot+=12){
            if(driver.read(slot,&record,sizeof record)&&record.read(s)&&record.serial>generation){
                last=s;generation=record.serial;best=slot;
            }
        }
        if(!generation)return false;
        notice=generation;noticeTime=last.seconds;
        last.restore(g);
        // Old builds could save a detached rail passenger. Only borrow
        // a position from the preceding generation in the same visit.
        // Restore always validates that floor against the newest world.
        if(best&&(last.flags&Save::HasPosition)&&g.room().outside()&&
           (g.safeSide!=last.side||g.safe.x!=last.x||g.safe.z!=last.z||fabsf(g.safe.y-last.y)>.03f)&&
           driver.read(16-best,&record,sizeof record)&&record.read(s)&&record.serial+1==generation&&
           (s.flags&Save::HasPosition)&&s.location==last.location&&s.portal==last.portal&&
           s.history.created==last.history.created&&s.seconds<=last.seconds&&
           !((s.flags^last.flags)&Save::FromPipe)){
            const Vec3 prior{s.x,s.y,s.z};
            unsigned side=s.side,behind=s.flags&Save::Behind;
            s=last;
            s.side=side;s.x=prior.x;s.y=prior.y;s.z=prior.z;
            s.flags=(s.flags&~Save::Behind)|behind;
            s.restore(g);
        }
        revision=g.revision;return true;
    }
    bool store(const Save& s){
        Record record{};
        if(!record.encode(s,generation+1))return false;
        unsigned slot=2+12*((generation+1)&1);
        unsigned length=(16+record.size+31)&~31u;
        // The checksum and serial are committed last.
        auto p=reinterpret_cast<const uint8_t*>(&record);
        for(unsigned at=256;at<length;at+=256){
            unsigned n=length-at;
            if(!driver.write(slot+at/256,p+at,n>256?256:n))return false;
        }
        if(!driver.write(slot,p,length>256?256:length))return false;
        Save verify{};
        return driver.read(slot,&record,length)&&record.read(verify)&&
            record.serial==generation+1&&!memcmp(&verify,&s,sizeof s);
    }
    // Match Flow::launchPlus. Keep the world ledger, including the clock
    // epoch and collected items. Reset only the opening and start point.
    bool startPlus(Game& g){
        if(!generation||!(last.history.global&WorldHistory::CanPlus))return false;
        Save next=last;
        next.history.global=(next.history.global|WorldHistory::Plus)&
                            ~(WorldHistory::CanPlus|WorldHistory::FirstPerson);
        next.flags=Save::Used;
        next.location=House;
        next.portal=next.side=next.pending=0;
        next.progress.visited[World>>5]&=~(1u<<(World&31));
        next.progress.visited[Village>>5]&=~(1u<<(Village&31));
        // Commit to the alternate journal before changing the live game.
        if(!next.valid()||!store(next)){warning=true;return false;}
        next.restore(g);
        g.flow.screen=Screen::Play;
        last=next;++generation;revision=g.revision;
        notice=generation;noticeTime=last.seconds;
        warning=false;retry=0;
        return true;
    }
    void update(Game& g,bool force=false){
        if(force)retry=0;
        if(retry){--retry;return;}
        bool ending=g.flow.screen==Screen::Credits;
        // A cold boot cannot restore the film timer or the moving cube.
        // Retain the last playable landing until the credits commit.
        if(!ending&&(g.endingLevel()||g.ending.stage==Finale::Capture))return;
        if(ending&&last.location==House3D&&revision==g.revision&&generation&&
           (last.history.global&WorldHistory::CanPlus))return;
        if(!ending&&(g.phase!=Playing||g.location==Elders||g.turning()||g.warp.travelling))return;
        bool positionOnly=!force&&!ending&&generation&&last.location==g.location&&revision==g.revision;
        if(positionOnly&&(g.playTime-last.seconds<2.5f||
            (g.safe.x==last.x&&g.safe.y==last.y&&g.safe.z==last.z&&g.safeSide==last.side)))return;
        Save s{};s.capture(g);
        if(ending){
            s.location=House3D;s.side=s.portal=s.pending=0;
            s.flags&=~(Save::HasPosition|Save::Behind);
        }
        if(!s.valid()||!store(s)){warning=true;retry=180;return;}
        // Match Flow::checkpoint's 30 s reminder for movement alone.
        if(!positionOnly||warning||s.seconds-noticeTime>=30.f){
            notice=generation+1;noticeTime=s.seconds;
        }
        warning=false;last=s;revision=g.revision;++generation;
    }
};
}
#ifdef FEZ_FULL
#pragma GCC pop_options
#endif
