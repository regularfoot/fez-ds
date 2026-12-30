// VILLAGEVILLE_2D has one movable trile, the kitchen vase. It shares the
// front collision list with the walls. The windmill has no collider.
struct Pot {
    Vec3 pos{};
    float vx=0,vy=0,time=0;
    unsigned contact=0;
    Handling::Phase phase=Handling::None;
    bool grounded=true,broken=false,released=false;
    bool held()const{
        return !released&&(phase==Handling::Lifting||phase==Handling::Holding||
                           phase==Handling::Placing||phase==Handling::Tossing);
    }
} vase;
void vaseContact(){
    auto data=world.platforms.data;
    unsigned old=vase.contact,j=old;
    Platform tile=data[j];
    bool off=vase.broken||vase.held();
    float x=vase.pos.x;
    if(bool(tile.flags&32768)==off&&tile.lo==x-.5f&&tile.y==vase.pos.y+.5f&&tile.depth==vase.pos.z)return;
    tile.flags=(tile.flags&32767)|(off?32768:0);
    tile.lo=x-.5f;tile.hi=x+.5f;tile.depth=vase.pos.z;
    tile.y=tile.base=vase.pos.y+.5f;
    auto& view=world.views[0];
    while(j>view.first&&data[j-1].lo>tile.lo){data[j]=data[j-1];--j;}
    while(j+1<view.first+view.count&&data[j+1].lo<tile.lo){data[j]=data[j+1];++j;}
    data[j]=tile;
    if(player.hanging>=0){
        unsigned index=player.hanging;
        if(index==old)player.hanging=j;
        else if(old<index&&index<=j)--player.hanging;
        else if(j<=index&&index<old)++player.hanging;
    }
    vase.contact=j;
    if(old!=j){bands.base=nullptr;selectBands();}
    else if(bands.base==data+view.first)bands.expand(j-view.first,tile);
}
void resetVase(){
    vase={};
    if(flat()){
        vase.pos=pack.script.vase;
        vase.contact=world.movable[0];
    }
}
bool clearVase(float lo,float hi,float low,float high)const{
    for(auto& q:world.supports().window(lo,hi,low,high))
        if(!q.kind&&!q.shape()&&q.hi>lo&&q.lo<hi&&q.y>low&&q.bottom()<high)return false;
    return true;
}
bool vaseNearby()const{
    if(!flat()||vase.broken||!vase.grounded||player.background||!player.grounded||player.windup||door())return false;
    auto p=vase.pos;
    float dx=fabsf(p.x-player.pos.x);
    return dx>=.3f&&dx<1.6f&&fabsf(p.y-player.pos.y-.5f)<=.525f&&
        (fabsf(player.pos.z-p.z)<=.85f||world.frontAt(p.x,p.y)<=p.z+.51f);
}
void moveVase(){
    auto& v=vase;
    if(v.held()||v.broken||(v.grounded&&!v.vx))return;
    auto p=v.pos;
    v.vy=fmaxf(-.4f/Tick,v.vy-.4725f);
    float x=p.x+v.vx*Tick,y=p.y+v.vy*Tick;
    const Platform* ground=nullptr;
    auto plane=world.supports();
    for(auto& q:plane.window(x-.5f,x+.5f,fminf(p.y,y)-.51f,fmaxf(p.y,y)+.51f)){
        if(q.shape()||!q.solid()||q.hi<=x-.499f||q.lo>=x+.499f)continue;
        if(!q.kind&&p.y-.499f<q.y&&p.y+.499f>q.bottom()){
            if(p.x<=q.lo-.499f&&x>q.lo-.5f){x=q.lo-.5f;v.vx=0;}
            if(p.x>=q.hi+.499f&&x<q.hi+.5f){x=q.hi+.5f;v.vx=0;}
        }
        if(q.hi<=x-.499f||q.lo>=x+.499f)continue;
        if(v.vy>0&&!q.kind&&p.y+.5f<=q.bottom()+.001f&&y+.5f>q.bottom()){
            y=q.bottom()-.5f;v.vy=0;
        }
        if(q.y>p.y-.465f||q.y<y-.501f||v.vy>0)continue;
        float dist=fabsf(q.depth-p.z);
        if(dist>q.halfDepth()+.49f&&!plane.exposed(q,x))continue;
        if(!ground||q.y>ground->y||(q.y==ground->y&&dist<fabsf(ground->depth-p.z)))ground=&q;
    }
    v.grounded=ground!=nullptr;
    if(ground){
        if(v.vy< -4){v.broken=true;vaseContact();return;}
        if(fabsf(ground->depth-p.z)>ground->halfDepth()+.49f&&
           !(ground->depth>p.z&&world.frontAt(x,y)>p.z+.51f))p.z=ground->depth;
        y=ground->y+.5f;v.vy=0;v.vx*=.85f;
        if(fabsf(v.vx)<.02f)v.vx=0;
    }else v.vx*=.9975f;
    v.pos={x,y,p.z};
    if(y<world.minimumY-4){v.pos=pack.script.vase;v.vx=v.vy=0;}
    vaseContact();
}
void releaseVase(bool toss){
    vase.vx=toss?player.speed*.5f+(player.left?-1:1)*(.08f/Tick):0;
    vase.vy=toss?player.vertical*.5f+.08f/Tick:0;
    vase.released=true;vase.grounded=false;player.carrying=0;vaseContact();
}
void carryVase(float dt){
    auto& p=player;
    bool air=!p.grounded||p.windup>0;
    bool jump=air||(p.clip==CarryJump&&p.timer<world.length(CarryJump));
    bool walk=!jump&&fabsf(p.speed)>.12f;
    p.pose(jump?CarryJump:walk?CarryWalk:Carry);
    p.timer+=dt*(jump?1:1.2f);
    float t=p.timer;
    if(jump){
        float len=world.length(CarryJump);
        p.timer=!air?fmaxf(t,len*.75f):p.vertical<0?
            fminf(len*.75f-.001f,fmaxf(len*.5f,t)):fminf(t,len*.499f);
        t=fminf(p.timer,len-.001f);
    }
    unsigned f=(p.frameIndex=world.atTime(p.clip,t))&7;
    constexpr int walkY[]={0,2,3,2,-1,2,3,2},jumpY[]={-3,3,2,-2,0,2,-3,-2};
    int dx=jump&&f==1?0:1,dy=jump?jumpY[f]:walk?walkY[f]:0;
    vase.pos={p.pos.x+(p.left?-dx:dx)/16.f,p.pos.y+1.499f+(dy-5)/16.f,p.pos.z};
}
// Return true when a handling clip owns this tick. While carrying, the
// shared Player still resolves thrust, landing, jump height and headroom.
// The vase is confined to the introductory projection. Keep its
// handling code compact in the 4 MiB launcher used by both DS models.
#if defined(__arm__) && !defined(__clang__) && defined(FEZ_LAUNCHER)
__attribute__((noinline,optimize("Os"),target("thumb")))
#endif
bool handleVase(int keys,int pressed){
    moveVase();
    auto& p=player;auto& v=vase;
    bool action=pressed&InteractKey;
    int move=!!(keys&Right)-!!(keys&Left);
    if(v.phase==Handling::Holding){
        if(!action||p.windup||p.background)return false;
        if(move)p.left=move<0;
        if(!(keys&Down)&&(move||(keys&Up)))v.phase=Handling::Tossing;
        else{
            float x=p.pos.x+(p.left?-.8125f:.8125f);
            if(!clearVase(x-.495f,x+.495f,p.pos.y+.005f,p.pos.y+.995f))return false;
            p.speed=0;v.phase=Handling::Placing;
        }
        v.time=0;
    }else if(v.phase==Handling::None||v.phase==Handling::Pushing){
        float dx=v.pos.x-p.pos.x;
        if(!vaseNearby()||(pressed&JumpKey)||(!action&&(dx*move<=0||fabsf(dx)>Player::Radius+.56f))){
            v.phase=Handling::None;return false;
        }
        p.left=dx<0;
        int dir=p.left?-1:1;
        if(!action){
            if(v.phase!=Handling::Pushing)v.time=0;
            v.phase=Handling::Pushing;v.time+=Tick;
            bool pushing=v.time>=world.length(Grab);
            if(pushing)v.vx=(v.vx+.15f*2.35f*move)*.85f;
            p.speed=0;p.pos.x=v.pos.x-dir*.8125f;
            p.pose(pushing?Push:Grab);
            p.timer=pushing?p.timer+Tick:fminf(v.time,world.length(Grab)-.001f);
            p.frameIndex=world.atTime(p.clip,p.timer);
            return true;
        }
        if(!clearVase(v.pos.x-.496f,v.pos.x+.496f,v.pos.y+.496f,v.pos.y+1.496f)||
           !clearVase(fminf(v.pos.x,p.pos.x),fmaxf(v.pos.x,p.pos.x),p.pos.y+.005f,p.pos.y+Player::Height-.005f))return false;
        p.pos.x=v.pos.x-dir*.6875f;p.carrying=1;p.speed=0;
        v.phase=Handling::Lifting;v.released=v.grounded=false;v.time=v.vx=v.vy=0;
        vaseContact();
    }
    bool toss=v.phase==Handling::Tossing,placing=v.phase==Handling::Placing;
    if(((toss||placing)&&!p.grounded)||(toss&&p.speed)){
        Input air{};air.jumpHeld=keys&JumpKey;p.tick(world,air,Tick);
        if(p.freeFall){
            if(!v.released)releaseVase(false);
            v.phase=Handling::None;p.pose(AirPanic);return true;
        }
    }
    v.time+=Tick;
    p.pose(toss?Throw:placing?DropTrile:Lift);
    p.timer=fminf(world.length(p.clip)-.001f,v.time);
    unsigned frame=p.frameIndex=world.atTime(p.clip,p.timer);
    int dir=p.left?-1:1;
    if(!toss){
        constexpr int lift[][2]={{0,0},{0,0},{1,2},{4,9},{8,14},{9,14},{10,10},{10,11}};
        unsigned i=placing?world.count(p.clip)-1-frame:frame;
        auto& offset=lift[i<8?i:7];
        v.pos={p.pos.x+dir*((placing?.8125f:.6875f)-offset[0]/16.f),
               p.pos.y+.5f+offset[1]/16.f,p.pos.z};
    }else if(!v.released){
        v.pos={p.pos.x+dir*(frame?.125f:0),p.pos.y+(frame?21:18)/16.f,p.pos.z};
        if(frame>1)releaseVase(true);
    }
    if(v.time>=world.length(p.clip)){
        if(v.phase==Handling::Lifting){v.phase=Handling::Holding;carryVase(0);}
        else{
            if(!v.released)releaseVase(toss);
            v.phase=Handling::None;
            if(p.grounded)p.pose(Idle);else p.animate(world,{},0,false,false);
        }
    }
    return true;
}
