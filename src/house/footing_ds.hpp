#pragma once
#include "room.hpp"
#ifndef __arm__
#include <algorithm>
#include <vector>
#endif

namespace footing {
using namespace fez;

// Keep kind 0 intact for side sweeps and ceilings. Bit 7 is damage, bit 6
// is unused in the source materials (checked on import). Only the DS room
// tables carry this bit. A blocked top never reaches the footstep code.
constexpr unsigned Buried=64;
inline bool top(const Platform& p){return p.solid()&&!(p.surface&Buried);}
// A rim hidden by the crown in this projection can still be stood on
// after rotating a quarter turn from its exposed side. Only an exact
// rear contact may use that half of the original block.
inline bool actual(const Platform& p){return top(p)||(p.active()&&p.kind==1&&(p.surface&Buried));}

#if defined(__arm__) && !defined(__clang__)
#define FEZ_FOOTING_COLD __attribute__((noinline,optimize("Os"),target("thumb")))
#else
#define FEZ_FOOTING_COLD
#endif

// HugWalls separates by .002. A narrow, already occupied top may be
// flush against the higher step behind it. The exact contact and the
// touching back plane rule out a projected wall or an isolated mask.
FEZ_FOOTING_COLD inline bool rim(const Platform& p,float d,const Platform* step){
    return p.active()&&p.kind==1&&(p.surface&Buried)&&!p.thin()&&!p.maskOnly()&&
           !p.motion&&!p.shape()&&!p.harmful()&&p.halfDepth()<.5f&&fabsf(p.front()+.002f-d)<.0001f&&
           step&&step->kind==1&&step->y>p.y&&step->y<p.y+1&&
           step->front()==p.depth-p.halfDepth();
}

// A thin surface (pipe, post, mailbox) participates in HugWalls
// only if the cell below it is load bearing. A suspended section
// still occludes the sprite, but cannot push it off the real ledge.
FEZ_FOOTING_COLD inline bool mounted(const Supports& plane,const Platform& t,float x,float feet,float depth){
    // Retain normal airborne wall sweeps. Suppress the push only for
    // feet in contact with an actual floor on their current layer.
    auto floor=plane.floorAt(x,feet-.001f,depth,feet);
    if(!floor||floor->y!=feet||fabsf(floor->depth-depth)>floor->halfDepth())return true;
    float y=t.bottom()-.001f;
    for(const auto& p:plane.window(x,x,y,y)){
        if(x>=p.lo&&x<p.hi&&y>=p.bottom()&&y<p.y&&p.solid()&&
           fabsf(p.depth-t.depth)<=p.halfDepth())return true;
    }
    return false;
}

// A stationary turn can leave the character behind a thin surface.
// Upon walking, test the deep layer separately from the visible surface.
// A real wall at either shoulder or foot keeps the back plane active.
FEZ_FOOTING_COLD inline bool stepForward(const Room& r,Player& p){
    const auto plane=r.supports();
    float x=r.across(p.pos),d=r.depth(p.pos),y=p.pos.y;
    constexpr float h=Player::Radius-.001f;
    const float feet[]={x-h,x+h,x},rows[]={y+.001f,y+Player::Height-.001f};
    for(int i=0;i<2;++i)for(float v:rows){
        auto t=plane.nearest(feet[i],v);
        if(t&&!t->thin()&&(t->kind==1||t->kind==2)&&t->depth>d)return false;
    }
    auto wall=plane.walls(x,y,d);
    // A grazing contact is not a transition from behind the obstacle.
    if(!wall.behind)return false;
    float target=wall.depth;
    for(float u:feet){
        auto t=plane.floorAt(u,y-.001f,target,y);
        if(!t||t->y!=y||t->motion||t->shape()||t->harmful()||t->thin()||t->maskOnly())continue;
        if(fabsf(t->depth-target)>t->halfDepth()||
           r.sealed(r.side,u,y+.001f,target))continue;
        p.pos=r.point(x,y,target);
        p.background=false;
        return true;
    }
    return false;
}


// Post-rotation HugWalls checks the four corners at their actual depths.
// The reverse ray fills gaps in the projected walls. If there is already
// a contact, require the entire old stance to fit on the second face.
FEZ_FOOTING_COLD inline bool separate(const Room& r,unsigned next,int direction,
                                      float& along,float y,float depth){
    constexpr float radius=Player::Radius-.001f;
    float push=0;
    for(int i=0;i<2;i++){
        int side=i?-1:1;
        float u=along*side;
        bool primary=push>0;
        auto plane=r.supports(next^(i*2));
        for(const auto& w:plane.window(u-radius,u+radius,y,y+Player::Height)){
            if(!w.active()||!w.kind||(w.thin()&&!(w.flags&2)))continue;
            float offset=direction*(depth-w.depth*side);
            if(offset< -w.halfDepth()||offset>=w.halfDepth()||
               (primary&&fabsf(offset)+Player::Radius>w.halfDepth()))continue;
            if(w.hi<=u-radius||w.lo>u+radius||(w.lo>u-radius&&w.hi<=u+radius))continue;
            if(w.y<=y+.001f||w.bottom()>y+Player::Height-.001f||
               (w.bottom()>y+.001f&&w.y<=y+Player::Height-.001f))continue;
            float edge=direction*(along-side*(w.lo+w.hi)*.5f)+w.halfDepth();
            float correction=edge+Player::Radius-.002f;
            // Limit each push to one trile. A protruding overhead block
            // beyond that limit leaves no landing except at a flush seam.
            if(correction>push&&correction<1.f)push=correction;
            if(w.bottom()>y&&correction>1.f&&fabsf(edge-1.f)>.001f)return false;
        }
    }
    along-=direction*push;
    return true;
}

// HugWalls can move Gomez in front of his support in projection.
// DetermineInBackground rechecks the old feet if both new views miss.
FEZ_FOOTING_COLD inline void turnSupport(const Room& r,const Player& p,int direction,Vec3& resolved){
    if((direction!=1&&direction!=-1)||!p.grounded||p.motion||p.background||
       p.carrying||p.hanging>=0||p.climbing>=0||p.swimming()||p.pulling())return;
    const auto old=r.supports();
    float oldX=r.across(p.pos),oldDepth=r.depth(p.pos),y=p.pos.y;
    // Probe just behind the current position to distinguish an actual
    // wall contact from the unmodified depth returned on a miss.
    auto wall=old.walls(oldX,y,oldDepth-.002f);
    const bool pushed=wall.any&&fabsf(wall.depth-oldDepth)<=.001f;

    // During a quarter turn the two-trixel centre offset changes axis.
    unsigned next=(r.side+4+direction)&3;
    float sign=p.left?-1.f:1.f,probe=y-.03125f;
    // A wall may hide the middle of the ledge between the feet.
    const Platform* previous=nullptr;
    const float stance[]={oldX,oldX-Player::Radius+.001f,oldX+Player::Radius-.001f};
    for(float u:stance){
        auto f=old.floorAt(u,probe,oldDepth,y);
        if(f&&f->y==y){previous=f;break;}
    }
    if(!previous||previous->motion||previous->shape()||previous->harmful())return;
    float center=oldX-sign*.125f;
    float along=Room::across(next,p.pos)+sign*.125f;
    float depth=direction*center;
    if(!pushed){
        // With a real narrow support, only a two-trixel centre shift
        // across the lip can remove the rear contact on a turn.
        if(previous->hi-previous->lo>=2*Player::Radius||oldX<previous->lo||oldX>=previous->hi||
           (center>=previous->lo&&center<previous->hi)||fabsf(oldDepth-previous->depth)>previous->halfDepth())return;
    }else if(oldDepth-previous->depth<=previous->halfDepth()+.25f)return;
    auto front=r.supports(next);
    // CorrectWallOverlap pushes clear of solid sides before testing the
    // feet. An unsupported position must keep the original drop.
    float shift=0;
    for(int i=0;i<4;i++){
        float q=along+(i&2?-1:1)*(Player::Radius-.001f);
        auto block=front.nearest(q,y+(i&1?.001f:Player::Height-.001f));
        if(!block||block->kind||block->motion||block->thin())continue;
        float delta=((block->lo+block->hi)*.5f>along?block->lo:block->hi)-q;
        if(fabsf(delta)>fabsf(shift))shift=delta;
    }
    if(shift)along+=shift+(shift>0?.002f:-.002f);
    // Probe both rays. A higher face blocks the ray but cannot be a landing.
    unsigned hit=0;
    bool landing=false;
    for(unsigned i=0;i<2;++i){
        auto plane=r.supports(next^(i*2));
        const float samples[]={along-Player::Radius,along,along+Player::Radius};
        for(float u:samples){
            auto face=plane.nearest(i?-u:u,probe);
            if(face&&face->solid()){hit|=1u<<i;landing|=face->y==y;}
        }
    }
    if(hit&&landing&&!shift&&previous->halfDepth()>=.125f)return;
    const Vec3 rotated=Room::unproject(next,along,y,depth);
    if(!pushed){
        if((hit==1||hit==2)&&!landing&&front.walls(along,y,depth).behind)resolved=rotated;
        return;
    }
    if(hit){resolved=rotated;return;}
    if(front.walls(along,y,depth).behind){
        // Keep real depth until the opposite plane resolves a rear contact.
        resolved=Room::unproject(next,along,y,direction*oldX);
        return;
    }
    // The rotated body is one trile wide in the old projection.
    // Match CollideEdge's priority: near foot, centre, far foot.
    const float feet[]={center-sign*.5f,center,center+sign*.5f};
    const Platform* floor=nullptr;
    for(float u:feet){
        auto f=old.floorAt(u,probe,oldDepth,y);
        if(!f||fabsf(f->y-y)>.001f)continue;
        if(f->hi-f->lo<2*Player::Radius&&u<=f->lo)continue;
        if(f->halfDepth()<.125f)return;
        if(u==center){
            // If only the rear corner touched a masking volume, an
            // empty leading foot is not enough to cross the seam.
            auto mask=old.nearest(oldX+sign*(Player::Radius-.001f),y+.001f);
            float mid=(f->lo+f->hi)*.5f;
            if(mask&&mask->maskOnly()&&fabsf(mid-center)>Player::Radius&&
               (mid<mask->lo||mid>=mask->hi))return;
        }
        if(f->motion||f->shape()||f->harmful()||f->thin()||f->maskOnly()||
           fabsf(oldDepth-f->depth)<=f->halfDepth()+.25f)return;
        floor=f;break;
    }
    if(!floor){resolved=rotated;return;}
    along=-direction*floor->depth;
    depth=direction*(floor->lo+floor->hi)*.5f;
    // Never pull the player across a gap onto a covered higher layer.
    auto landingFace=front.nearest(along,probe);
    if(landingFace&&landingFace->solid()&&landingFace->y>y&&
       landingFace->front()<depth-.5f&&!front.walls(along,y,depth).behind){
        resolved=rotated;return;
    }
    resolved=separate(r,next,direction,along,y,depth)?Room::unproject(next,along,y,depth):rotated;
}

// A projected edge can put the player several blocks in front of the
// ledge. Find the landing axis before it becomes visible. The real turn
// still resolves the live floor on its last tick, including any motion.
FEZ_FOOTING_COLD inline float turnShift(const Room& r,const Player& p,int direction,Vec3& camera){
    if(!r.outside())return 0;
    Vec3 landing=p.pos;
    turnSupport(r,p,direction,landing);
    bool side=r.side&1;
    float next=side?landing.x:landing.z;
    float delta=next-(side?p.pos.x:p.pos.z);
    if(fabsf(delta)<=.5f)return 0;
    // Only the axis perpendicular to the current screen is free.
    (side?camera.x:camera.z)=next;
    return delta;
}

inline void projectTurn(Vec3& pos,unsigned side,float shift){
    (side&1?pos.x:pos.z)+=shift;
}

#undef FEZ_FOOTING_COLD

// GomezHost darkens the visible sprite over half a second. Wall
// silhouettes use their own pass and do not inherit this shading.
inline unsigned char layerStep(unsigned char value,const Player& p){
    if(p.hanging>=0||p.pulling()||p.changingGrip())return 0;
    return p.background?(value<30?value+1:30):(value?value-1:0);
}
inline unsigned layerInk(unsigned ink,unsigned amount){
    if(!amount)return ink;
    unsigned gain=32-((amount*17+16)>>5);
    return (ink&0x8000)|((((ink&0x7c1f)*gain)>>5)&0x7c1f)|((((ink&0x03e0)*gain)>>5)&0x03e0);
}




// A straight grab keeps its collision anchor inside the held block. Put
// the sprite against the front of that same lip, plus the usual billboard
// offset. Never pull a rear grip through the wall or across a camera turn.
inline Vec3 gripPlane(const Room& r,const Player& p,Vec3 pos){
    if((p.hanging<0&&!p.pulling())||p.background||p.gripSide!=r.side)return pos;
    float x=r.across(p.hoistTo);
    auto lip=r.supports().nearest(x,p.hoistTo.y-.001f);
    if(!lip||!top(*lip)||lip->y!=p.hoistTo.y||lip->front()<=r.depth(pos))return pos;
    return r.point(r.across(pos),pos.y,lip->front());
}

#ifndef __arm__
// All geometry work happens while packing the ROM. Leave movable, fragile,
// thin and hazardous tiles to the original live collision code.
inline bool fixed(const Platform& p){
    return p.active()&&!p.motion&&!p.shape()&&!p.thin()&&!p.harmful();
}
inline bool brick(const Platform& p){
    return p.kind==1&&fixed(p)&&p.hi-p.lo==1&&p.thickness==32&&p.height==16;
}

// As in the original facade check, require two adjacent columns. For
// mixed materials, check the actual near face below, at and above the
// seam. A projecting beam or an inset at the base can be a real step.
inline bool column(Supports plane,const Platform& t,float lo){
    float x=lo+.5f;
    auto aligned=[&](int row){
        auto q=plane.nearest(x,t.y+row-.5f);
        return q&&brick(*q)&&q->lo==lo&&q->depth==t.depth&&q->y==t.y+row;
    };
    return aligned(0)&&aligned(1)&&aligned(-1);
}

// Two adjacent uninterrupted columns with four aligned courses.
// A non-supporting tile can still form the front face of a wall.
inline bool maskedColumn(Supports plane,const Platform& t,float lo){
    for(int row=-1;row<=2;row++){
        auto q=plane.nearest(lo+.5f,t.y+row-.5f);
        if(!q||!fixed(*q)||q->maskOnly()||q->lo!=lo||q->hi!=lo+1||
           q->y!=t.y+row||q->depth!=t.depth||q->height!=16||q->thickness!=32||
           (q->kind!=1&&q->kind!=2))return false;
    }
    return true;
}

inline bool blocked(Supports plane,const Platform& t){
    float x=(t.lo+t.hi)*.5f;
    for(const auto& q:plane.contacts(x,x))
        if(!q.kind&&fixed(q)&&q.lo<=t.lo&&q.hi>=t.hi&&q.thickness==t.thickness&&
           q.depth==t.depth&&q.bottom()<=t.y&&q.y>t.y)return true;
    return false;
}

// BIG_OWL and PYRAMID use a half-height rim under a narrower, staggered
// cap. Identify this layout before changing any of the four projections.
// A simple half-step in front of a wall must retain its full width.
inline bool hasCap(Supports plane,const Platform& t){
    if(t.y!=floorf(t.y)+.5f||!brick(t))return false;
    for(const auto& q:plane.contacts(t.lo,t.hi))
        if(brick(q)&&q.y==t.y+.5f&&q.surface==t.surface&&
           q.depth==t.depth&&fabsf(q.lo-t.lo)==.5f)return true;
    return false;
}

inline void trimRim(Supports plane,const Platform& t,Platform& out){
    float lo=t.lo,hi=t.hi;bool near=false,far=false;
    for(const auto& q:plane.contacts(t.lo,t.hi)){
        if(q.y!=t.y+.5f||!brick(q)||q.surface!=t.surface||fabsf(q.depth-t.depth)>.5f)continue;
        if(q.hi<=t.lo||q.lo>=t.hi)continue;
        near|=q.depth>=t.depth;far|=q.depth<=t.depth;
        if(q.lo<=lo&&q.hi>lo)lo=q.hi;
        if(q.hi>=hi&&q.lo<hi)hi=q.lo;
    }
    if(lo>=hi){
        if(near!=far){
            out.depth+=near?-.25f:.25f;
            out.thickness=16;
            out.surface|=Buried;
            return;
        }
        // Keep the remaining lower half opaque. The upper half belongs
        // to the cap, including for upward grabs from below the rim.
        out.kind=2;
        out.y=out.base=t.y-.5f;
        out.height=8;
    }else{
        out.lo=lo;out.hi=hi;
    }
}

// A merged projection may lack the occluder at this depth. Use the
// original grid for the visible face at the foot of a wall. A hidden
// depth can still be an actual rear contact after a turn. Keep the
// unprojected support tests for those and for all moving scenery.
inline bool closedFace(Supports plane,unsigned side,const Platform& t,
                       const unsigned* begin,const unsigned* end){
    if(begin==end || plane.nearest(t.lo+.5f,t.y-.001f)!=&t)return false;
    Vec3 p=Room::unproject(side,t.lo+.5f,t.y,t.depth);
    if(p.x<0||p.y<0||p.z<0||p.x>=1024||p.y>=1024||p.z>=1024||
       p.x!=floorf(p.x)+.5f||p.y!=floorf(p.y)||p.z!=floorf(p.z)+.5f)return false;
    unsigned key=(side<<30)|(unsigned(p.x)<<20)|(unsigned(p.y)<<10)|unsigned(p.z);
    return std::binary_search(begin,end,key);
}

inline bool prepare(Room& room,const unsigned* offsets,const unsigned* joints){
    if(room.info.location>=LocationCount)return false;
    const auto* begin=joints+offsets[room.info.location];
    const auto* end=joints+offsets[room.info.location+1];
    std::vector<float> rims;
    for(unsigned s=0;s<4;++s){
        auto plane=room.supports(s);
        for(const auto& t:plane){
            if(t.surface&Buried)return false;
            if(hasCap(plane,t)&&std::find(rims.begin(),rims.end(),t.y)==rims.end())
                rims.push_back(t.y);
        }
    }
    for(unsigned s=0;s<4;++s){
        auto plane=room.supports(s);
        if(!plane.size)continue;
        // Test an immutable projection, so editing one row cannot change
        // which row is nearest for the next column or the opposite rim.
        std::vector<Platform> result(plane.begin(),plane.end());
        for(const auto& t:plane){
            if(!fixed(t)||!t.solid())continue;
            auto& out=result[&t-plane.data];
            // The flat house uses overlapping solid blocks for its walkable shelves.
            if(room.info.location!=House&&blocked(plane,t)){
                if(!t.kind)out.surface|=Buried;
                else out.kind=2;
            }else if(brick(t)){
                // Inspect masonry before narrowing a half-height rim. Otherwise
                // the row under the clipped stone becomes a false foothold.
                bool stacked=false;
                if(!rims.empty())for(const auto& q:plane.contacts(t.lo+.5f,t.lo+.5f))
                    if(brick(q)&&q.lo==t.lo&&q.depth==t.depth&&q.y==t.y+1&&q.surface==t.surface)
                        {stacked=true;break;}
                bool wall=column(plane,t,t.lo)&&(column(plane,t,t.lo-1)||column(plane,t,t.hi));
                if(!wall&&!stacked)wall=maskedColumn(plane,t,t.lo)&&
                    (maskedColumn(plane,t,t.lo-1)||maskedColumn(plane,t,t.hi));
                if(stacked||wall||closedFace(plane,s,t,begin,end))
                    out.kind=3; // pending joint, resolved by Room::read
                else if(std::find(rims.begin(),rims.end(),t.y)!=rims.end())
                    trimRim(plane,t,out);
            }
        }
        // contacts() binary-searches the left edge. Clipping a right rim
        // can move it past other depths in the column.
        auto order=[](const Platform& a,const Platform& b){return a.lo<b.lo;};
        if(!std::is_sorted(result.begin(),result.end(),order))
            std::stable_sort(result.begin(),result.end(),order);
        std::copy(result.begin(),result.end(),room.platforms.data+room.views[s].first);
        room.indexMovable(s);
    }
    return true;
}
#endif
}
