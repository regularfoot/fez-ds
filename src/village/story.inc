// Included in Travel. The camera moves independently from the player's
// collider. A script can pause for a page without advancing game physics.
enum SceneStep { Free, Delivery, Reading, Meeting, Gift, Spiral, Talk, Pan, Return };
SceneStep scene=Free;
bool (*swap)(unsigned)=nullptr;
bool delivered=false,mailRead=false,met=false,dotDone=false,gateOpen=false,towerSeen=false;
bool mediaError=false,saveError=false,looseKey=false;
unsigned towerBits=0,gateAge=0,age=0,segment=0,scriptPage=0,motionClock=0;
float localTime=0,duration=0;
Vec3 cameraPos{},dot{},from{},to{};
DotLight dotLight{};
float dotSpin=0,dotPulse=0,dotSize=.75f,dotYaw=0;
Vec3 dotCenter{};
bool tower()const{return outside&&world.info.location==Tower;}
// Both the street and its five interiors belong to the village before
// the ceremony. Keep these visits separate from the later world map.
unsigned firstVisits=1;
bool prologue()const{return world.info.location==Village;}
bool flat()const{return outside&&prologue();}
unsigned openDoors()const{return prologue()?firstVisits:visited;}
bool dotScene()const{return scene==Spiral||scene==Talk||scene==Pan||scene==Return;}
#include "collection.inc"
unsigned cubes()const{return awardedGold()+((anti>>6)&1)+((anti>>7)&1);}
unsigned bits()const{return tower()?towerBits:collected;}
bool letterNearby()const{return flat()&&!mailRead&&player.grounded&&!door()&&pack.script.mail.inside(player.pos,.4f);}
bool elderNearby()const{return flat()&&player.grounded&&!door()&&pack.script.summit.inside(player.pos,.5f);}
const char16_t* letterText()const{
#ifdef FEZ_LAUNCHER
    return cards::captions.letter;
#else
    return pack.get<char16_t>(pack.script.letter);
#endif
}
template<class P> bool advancePage(P& index,unsigned count,unsigned source){
#ifdef FEZ_LAUNCHER
    return cards::captions.advance(index,count,source);
#else
    (void)source;
    if(unsigned(index)+1>=count)return false;
    ++index;return true;
#endif
}
unsigned revealTime()const{
    auto text=letterText();
    unsigned n=0;while(n<159&&text[n])++n;
    return n*4;
}
const Line& line()const{
    unsigned base=scene==Meeting?pack.script.firstElder:pack.script.firstDot;
    return pack.get<Line>(pack.pages)[base+scriptPage];
}
float wave(int phase)const{return pack.spin[phase&255].sine*(1.f/4096);}
float ease(float t)const{return .5f-.5f*wave(64+int(128*bounded(t)+.5f));}
Vec3 capsule()const{
    auto t=age*Tick,insert=pack.script.insertAt;
    if(scene==Delivery&&t<insert+12.5f){
        float slide=bounded((t-insert)*2);
        return {30.4375f-3.9375f*bounded((t-3)/(insert-3))+(t<3?.25f:-.25f)-slide*slide,
                49.375f+(t>=insert?.375f:0),10};
    }
    float fall=scene==Delivery?bounded(1-(insert+13.25f-t)*2):1;
    return {20.5f,21.75f-fall*fall*fall,23.5f};
}
#if defined(FEZ_LAUNCHER) && defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os"),target("thumb")))
#endif
void changeLevel(unsigned location,int entry){
    if(location!=pack.info.location){
        if(!swap||!swap(location)){
            mediaError=true;
            if(pack.info.location!=World&&swap)swap(World);
            entry=0;
        }
        bindWorld();
    }
    enter(true,entry);
}
void startDelivery(){
    changeLevel(Village,0);
    if(!flat())return;
    scene=Delivery;age=0;segment=1;localTime=0;destination=-1;
    cameraPos=pack.script.path[0].point;
}
void deliver(){
    auto& path=pack.script.path;
    auto& shot=path[segment];
    localTime+=Tick;
    float t=bounded((localTime-shot.before)/shot.seconds);
    float k=shot.accel&&shot.decel?t+(ease(t)-t)*(t<.5f?shot.accel:shot.decel):
            t+(t*t-t)*(shot.accel-shot.decel);
    cameraPos=mix(cameraPos,mix(path[segment-1].point,shot.point,k),10*Tick);
    dim=16-int(16*bounded(age*Tick/.35f));
    float span=shot.before+shot.seconds+shot.after;
    if(localTime>=span){
        localTime-=span;
        if(++segment==16){
            delivered=true;scene=Free;elapsed=0;dim=0;
            player.pose(ExitDoor);
        }
    }
}
Vec3 anchor()const{
    auto p=player.pos;p.y+=Player::Height*.5f+4.f/room().zoom();return p;
}
// The original view turns around the village. Keep its projection of Dot
// while drawing just the landing side of the village on the DS.
void orbitSample(){
    unsigned count=pack.script.flightCount;
    if(count<2){dot=cameraPos;dotYaw=0;return;}
    unsigned index=age/DotKey::Stride;
    int n=age%DotKey::Stride;
    if(index>=count-1){index=count-2;n=DotKey::Stride;}
    auto keys=pack.get<DotKey>(pack.script.flight)+index;
    auto blend=[n](int a,int b){return a+(b-a)*n*(1.f/DotKey::Stride);};
    Vec3 at=world.point(blend(keys[0].x,keys[1].x)/(256*Unit),
                        blend(keys[0].y,keys[1].y)/(256*Unit),0);
    dot={cameraPos.x+at.x,cameraPos.y+at.y,cameraPos.z+at.z};
    dotYaw=blend(keys[0].yaw,keys[1].yaw)/4096;
}
float descentDuration()const{
    return fmaxf(.5f,(pack.script.start.y-player.pos.y-.46875f)*.45f);
}
void startDot(){
    scene=Spiral;age=scriptPage=0;
    dotLight={};dotSpin=dotPulse=0;dotSize=world.hiddenDot()?0.f:50.f;
    from=pack.script.start;
    duration=descentDuration();
    cameraPos=from;
    dotCenter=cameraPos;
    // The donor records key zero after its first updateDot(Tick).
    flight(0);
}
void finishDot(){
    scene=Free;dotDone=true;dim=0;
    if(tower())towerSeen=true;
}
void nextLine(){
    unsigned old=line().focus;
    if(!advancePage(scriptPage,pack.script.dotCount,line().source)){
        scene=Return;age=0;from=cameraPos;to=anchor();return;
    }
    age=0;
    if(line().focus!=old||line().wait){
        from=dot;
        to=line().focus?pack.script.sights[line().focus-1]:anchor();
        float x=to.x-from.x,y=to.y-from.y,z=to.z-from.z;
        duration=line().focus==old?0:fmaxf(Tick,sqrtf(x*x+y*y+z*z)/5);
        scene=Pan;
    }
}
#ifdef __arm__
__attribute__((optimize("Os")))
#endif
void flight(int pressed){
    dotLight.step(Tick,0);
    dotSpin+=Tick;dotPulse+=Tick*(1+.5f*sinf(clock*Tick/3));
    float size=.75f+.2f*sinf(dotPulse*4/3);
    dotSize+=.05f*((scene==Return?0:size)-dotSize);
    float time=age*Tick;
    Vec3 goal=anchor();
    if(scene==Spiral){
        float t=sinf(bounded(time/duration)*1.570796327f);
        float k=.5f-.5f*cosf(bounded((t-.75f)*4)*3.141592654f);
        Vec3 center={from.x,from.y+(goal.y-from.y)*t,from.z};
        dotCenter=mix(center,goal,k);
        cameraPos=mix(cameraPos,dotCenter,.17f);
        if(time<duration){orbitSample();return;}
        if(time>=duration+1){scene=Talk;age=0;}
    }else if(scene==Return){
        cameraPos=mix(from,to,ease(time/.65f));
        dot=mix(dot,player.pos,.16f);
        if(time>=.65f)finishDot();
        return;
    }else if(scene==Talk&&(pressed&(JumpKey|Slow))&&age>=5){
        nextLine();return;
    }

    dotYaw*=.95f;
    float u=cosf(dotPulse),v=sinf(2*dotPulse);
    Vec3 aim;
    if((scene==Pan&&duration>0)||((scene==Pan||scene==Talk)&&line().focus)){
        // Follow the centre of the move with two filters. Only Dot traces
        // the figure eight, so the background stays still at each stop.
        bool flying=scene==Pan&&time<duration;
        float k=flying?.5f-.5f*cosf(time/duration*3.141592654f):1.f;
        aim=flying?mix(from,to,k):to;
        dotCenter=mix(dotCenter,aim,flying?.05f:.075f);
        cameraPos=mix(cameraPos,dotCenter,.17f);
        float radius=flying?.5f:1.f/3;
        Vec3 offset=world.point(radius*u,radius*v,0);
        aim.x+=offset.x;aim.y+=offset.y;aim.z+=offset.z;
    }else{
        Vec3 offset=world.point(((player.left?-1.5f:1.5f)+.1f*u)*(256.f/400),0,0);
        aim=player.pos;
        aim.x+=offset.x;aim.z+=offset.z;
        float y=player.pos.y+Player::Height*1.25f+.5f+.1f*v;
        aim.y=goal.y+(y-goal.y)*(192.f/240);
    }
    dot=mix(dot,aim,.05f);
    if(scene==Pan&&time>=duration+(line().wait?1.f:0.f)){scene=Talk;age=0;}
}
// Keep the full two-second pan from the original meeting. The DS field
// draws 16 texels per block while the next 240-line shot fits at 80%.
float meetingBlend()const{
    float t=bounded(age*(Tick*.5f));
    return t<.5f?2*t*t:1-2*(1-t)*(1-t);
}
void meetingView(){
    Vec3 goal=mix(player.pos,pack.script.start,.8f);
    followPos=mix(from,goal,meetingBlend());
}
#if defined(__arm__) && !defined(__clang__)
__attribute__((optimize("Os"),target("thumb")))
#endif
bool direct(int pressed){
    if(scene==Free){
        if(flat()&&!door()&&((pressed&Restart)||((pressed&InteractKey)&&letterNearby()))){
            if(pressed&Restart){delivered=mailRead=met=true;changeLevel(World,0);}
            else {scene=Reading;age=0;}
            return true;
        }
        if(!met&&elderNearby()&&(pack.script.summit.inside(player.pos)||(pressed&Slow))){
            from=followPos;scene=Meeting;scriptPage=age=0;return true;
        }
        return false;
    }
    ++age;
    if(pressed&Restart){
        if(scene==Delivery){delivered=true;scene=Free;elapsed=0;dim=0;segment=16;}
        else if(dotScene())finishDot();
        else if(scene==Reading){mailRead=true;scene=Free;}
        else {met=true;changeLevel(World,0);}
        return true;
    }
    if(scene==Delivery)deliver();
    else if(scene==Reading){
        if(pressed&(JumpKey|Slow)){
            if(age<revealTime())age=revealTime();
            else {mailRead=true;scene=Free;}
        }
    }else if(scene==Meeting){
        meetingView();
        if((pressed&(JumpKey|Slow))&&!advancePage(scriptPage,pack.script.elderCount,line().source)){
            scene=Gift;age=0;player.pose(LookUp);
        }
    }else if(scene==Gift){
        if(age==84)player.pose(WithFez);
        if(age>=84)player.frameIndex=world.atTime(WithFez,(age-84)*Tick);
        if(age>95)dim=int(bounded((age-95)*.025f)*16);
        if(age>=136){met=true;changeLevel(World,0);}
    }else flight(pressed);
    return true;
}
void gate(){
    if(!outside||flat()||tower()||gateOpen)return;
    const auto& d=world.doors[Homes];
    bool near=world.side==d.side&&!player.background&&fabsf(world.across(player.pos)-d.center())<2&&
        fabsf(player.pos.y+.46875f-d.bottom-2)<2&&world.depth(player.pos)>=d.gateDepth()+1;
    if(!cubes())return;
    if(near||gateAge>29){
        if(++gateAge>=236)gateOpen=true;
    }else if(gateAge)--gateAge;
}
void lifts(){
    if(!tower())return;
    unsigned id=player.motion;
    unsigned grip=player.climbing<0?0:world.climbs[player.climbing].motion();
    float was=world.offsets[id],held=world.offsets[grip];
    world.movePlatforms(++motionClock*Tick,true);
    if(grip)player.pos.y+=world.offsets[grip]-held;
    float dy=world.offsets[id]-was;
    player.releaseDelta=player.groundDelta>0&&!dy&&player.hanging<0&&player.climbing<0&&
        !player.pulling()?player.groundDelta:0;
    player.groundDelta=player.grounded?dy:0;
    if(id){
        player.pos.y+=dy;
        player.hoistFrom.y+=dy;player.hoistTo.y+=dy;
    }
}
