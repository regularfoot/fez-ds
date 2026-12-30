#pragma once
#include "input_tape.hpp"
#include "pad.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <vector>

namespace walk {
using namespace fez;
using Stops=std::vector<Vec3>;
static bool nearby(const Stops& stops,Vec3 p,float distance){
    return std::any_of(stops.begin(),stops.end(),[&](Vec3 q){
        return std::abs(p.x-q.x)+std::abs(p.y-q.y)+std::abs(p.z-q.z)<distance;
    });
}
// Discover ledges after rotations, climbs and jumps. Use only inputs from
// the supplied playthrough. Ignore the unlock bit so a second visit also
// covers the first ascent. No positions or changes go back to the player.
template<class Sample>
static void trail(Game& g,const char* tapeFile,Stops* path,Sample sample,const Stops* baked=nullptr){
    probe::InputTape tape{};
    assert(tape.open(tapeFile));
    g.reset();g.flow.boot(nullptr);
    unsigned previous=0;
    for(unsigned t=0;t<tape.total;++t){
        auto step=tape[t];assert(!tape.failed);
        g.replayEpoch+=step.slept();
        g.tick(testpad::decode(step.buttons(),previous));
        previous=step.buttons();
        auto i=g.location;
        if(!g.room().outside()||!g.room().rotatable()||i==AreaQuantum||!g.canRotate()||g.turning()||
           g.nav.closing>0||!g.player.grounded||g.player.carrying||g.ending.stage!=Finale::Off||
           (g.player.clip!=Idle&&!g.player.specialIdle()&&!g.player.glancing()))continue;
        auto p=g.sightPoint();
        // The independent sweep uses stops excluded from both the
        // doorway walks and this tape's normal visibility samples.
        if(baked&&nearby(baked[i],p,.16f))continue;
        if(nearby(path[i],p,baked?.34f:.75f))continue;
        path[i].push_back(p);
        sample(t,p);
    }
    assert(g.location==AreaTempleOfLove&&g.inventory.cubes()==64);
    tape.close();
}
}
