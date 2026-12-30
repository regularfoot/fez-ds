#pragma once
#include "room.hpp"
namespace campaign {
// Same targets as the 3DS listener. Unresolved crypt exits and
// self-transitions must never seek the current recording.
inline unsigned roomPlan(const fez::Game& g,unsigned room){
    return room*2+1+unsigned(!g.known(room));
}
inline unsigned transitionPlan(const fez::Game& g){
    using namespace fez;
    unsigned to=LocationCount;
    if(g.phase==Leaving&&g.crypt.from<0&&g.portal<g.room().info.portals)
        to=g.room().doors[g.portal].target;
    else if(g.pipe.phase==PipeRide::Intake||g.pipe.phase==PipeRide::FadeOut)
        to=g.pipe.target;
    else if(g.warp.travelling&&g.warp.phase<=LesserWarp::Whiteout)
        to=g.warp.major?g.warp.destination:g.room().warpTarget;
    return to<LocationCount&&to!=g.location?roomPlan(g,to):0;
}
}
