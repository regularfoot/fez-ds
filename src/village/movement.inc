// At 17 ms per tick, a stable foothold is remembered after ten ticks.
// Lifts are valid ground for a jump but never a permanent respawn point.
Vec3 safe{};
unsigned safeSide=0,still=0,falls=0,recovery=0;
bool safeBehind=false;
int approachingDoor=-1;
void walkToDoor(){
    auto& r=room();
    int n=approachingDoor;
    auto& d=r.doors[n];
    auto& p=player;
    if(p.clip==UnlockDoor){
        p.timer+=Tick;
        if(p.timer<r.length(UnlockDoor)){
            p.frameIndex=r.atTime(UnlockDoor,p.timer);
            return;
        }
        if(d.key())unlocked=true;
    }else{
        float u=r.across(p.pos),delta=d.center()-u;
        if(fabsf(delta)>.01f){
            p.left=delta<0;
            float speed=fabsf(p.speed)*.85f+.75f*4.7f*.15f;
            float step=fminf(speed*Tick,fabsf(delta))*(p.left?-1:1);
            p.speed=step/Tick;p.pos=r.point(u+step,p.pos.y,r.depth(p.pos));
            p.pose(Walk);p.timer+=Tick;p.frameIndex=r.atTime(Walk,p.timer);
            return;
        }
        p.left=false;p.speed=p.vertical=0;p.pos=r.doorway(n);
        if(outside&&!tower()&&n<Homes&&d.hinged()&&!(openDoors()&(1u<<n))&&(!d.key()||!unlocked)){
            p.pose(UnlockDoor);return;
        }
    }
    approachingDoor=-1;
    elapsed=0;p.pose(EnterDoor);
}
void markGround(){
    safe=player.pos;safeSide=room().side;safeBehind=player.background;still=0;
}
int viewStep()const{
    int normal=scaleStep(256);
    return scene==Meeting?normal+int((256-normal)*meetingBlend()+.5f):normal;
}
float headroom()const{
    unsigned z=room().zoom();
    return .5f+4.f/float(z?z:2);
}
void centerView(){
    followPos=player.pos;
    followPos.y+=headroom();
}
void respawn(){
    ++falls;
    auto& r=outside?world:house;
    if(flat()||!outside){
        if(flat()&&vase.held()){releaseVase(false);vase.phase=Handling::None;}
        r.side=r.doors[0].side;
        player.reset(r);
        player.pos=r.doorway(0);
    }else{
        r.side=safeSide;
        player.reset(r);
        player.pos=safe;
        player.background=safeBehind;
    }
    player.pose(Idle);
    direction=turnTick=queued=0;
    last=0;elapsed=0;
    selectBands();
    markGround();centerView();
    recovery=25;dim=11;
}
void afterMove(){
    if(wakingRoom()||door()||scene!=Free)return;
    const auto& r=room();
    if(player.freeFall){
        still=0;
        if(player.grounded){
            player.vertical=player.speed=0;player.pose(Die);
        }else if(player.departure-player.pos.y>36||(tower()&&player.pos.y+Player::Height*.5f<0)){
            respawn();
        }
    }else if((!outside||player.ignoreFall)&&player.pos.y<r.minimumY-3.5f){
        respawn();
    }else if(player.grounded&&!player.motion&&fabsf(player.speed)<.5f){
        if(++still>=10)markGround();
    }else still=0;
}
void follow(float lookX=0,float lookY=0){
    if(!outside||look.active||scene!=Free||direction||player.clip==Die)return;
    auto& r=world;
    float scale=viewStep()*(1.f/256);
    float x=r.across(player.pos),y=player.pos.y;
    float px=r.across(followPos);
    auto clamp=[](float v,float low,float high){return fmaxf(low,fminf(high,v));};
    if(player.freeFall){
        float drop=player.departure-y;
        if(drop<27&&(!tower()||followPos.y>6*scale+1)){
            float target=y+Player::Height*.5f-(drop-player.fallLimit(r))*5/27;
            followPos.y+=(target-followPos.y)*(12*Tick);
        }
        // Keep the entire impact within the DS's shorter field of view.
        followPos.y=clamp(followPos.y,y-4*scale,y+4.75f*scale);
        followPos=r.point(clamp(px,x-6*scale,x+6*scale),followPos.y,r.depth(followPos));
        return;
    }
    if(player.clip==Lower)
        y=player.hoistTo.y-.5f*Player::Height*bounded(player.timer/r.length(Lower));
    float bottom=flat()?r.info.spawn.y:r.minimumY;
    float margin=1.5f*scale;
    float target=clamp(px,x-margin,x+margin);
    float height=fmaxf(bottom,y)+headroom();
    if((lookX||lookY)&&!door()&&speaker<0&&!assembling){
        target=x+lookX*5.5f*scale;
        height=y+.5f+lookY*4*scale;
    }
    auto goal=r.point(target,height,r.depth(player.pos));
    float age=Tick*(player.grounded?7:4.5f);
    followPos.x+=(goal.x-followPos.x)*(Tick*6.5f);
    followPos.z+=(goal.z-followPos.z)*(Tick*6.5f);
    followPos.y+=(goal.y-followPos.y)*age;
    float limit=4.75f*scale;
    float u=clamp(r.across(followPos),x-6*scale,x+6*scale);
    followPos=r.point(u,clamp(followPos.y,y+1-limit,y+limit),r.depth(followPos));
}
// Sprite origins follow the actual ledge. Several of the source sheets
// already contain the whole displacement of the body.
Vec3 heroOrigin()const{
    auto& r=room();auto& p=player;auto pos=p.pos;
    if(assembling)pos.y+=rewardLift;
    float sign=p.left?-1.f:1.f;
    if(p.clip==OverLadder)
        return r.point(r.across(p.hoistFrom)+sign*6/16,p.hoistTo.y-1.f/16,r.depth(pos));
    if(p.clip==Lower)pos.y=p.hoistTo.y-10.f/16;
    else if(p.changingGrip()){
        float lip=r.across(pos)+(p.clip==LowerCorner?-sign:sign)*p.lipReach;
        float offset=p.clip==LowerCorner?-2.5f:p.clip==CornerToBack?-4.f:-2.f;
        return r.point(lip+sign*offset/16,p.hoistTo.y-9.f/16,r.depth(pos));
    }else if(p.clip==Corner||p.clip==PullCorner){
        float u=r.across(p.clip==PullCorner?p.hoistFrom:pos);
        float offset=p.lipReach+(p.clip==PullCorner?2.5f:-1.f)/16;
        return r.point(u+sign*offset,p.hoistTo.y-9.f/16,r.depth(pos));
    }else if(p.hanging>=0||p.pulling())pos.y=p.hoistTo.y-(p.clip==PullFront?8.f:9.f)/16;
    return pos;
}
