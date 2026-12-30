// Shared with the streamed levels: credit a part only at the end of
// the spline, and a cube only after the Victory pose has finished.
Collector collector{};
bool assembling=false;
float effectTime=0,rewardLift=0,rewardSpin=0;
unsigned totalBits()const{return __builtin_popcount(collected)+__builtin_popcount(towerBits);}
unsigned receivedBits()const{return totalBits()-collector.flying;}
unsigned awardedGold()const{
    unsigned n=receivedBits()/8;
    return n&&(collector.assemble||assembling)?n-1:n;
}
Vec3 collectorPos()const{
    Vec3 p=player.pos;
    p.y+=2.46875f+.1f*sinf(collector.angle*float(M_PI));
    return p;
}
void takeBit(Vec3 pos){
    auto& c=collector;
    if(c.hiddenFor>=3)c.shownFor=0;
    c.hiddenFor=0;
    auto d=room().point(c.nextRandom()&1?1.f:-1.f,0,0);
    c.flight[c.flying++]={pos,d,0,(totalBits()-1)%8};
}
void leaveCollector(){
    if(collector.flying&&totalBits()&&!(totalBits()%8))collector.assemble=true;
    collector.flying=0;
    collector.hiddenFor=3;collector.angle=0;
    assembling=false;rewardLift=0;
}
bool updateCollector(int pressed){
    auto& c=collector;
    if(!direction)c.time+=Tick;
    if(c.flying||(c.hiddenFor<2&&receivedBits()%8))c.angle+=Tick;
    if(c.hiddenFor<3)c.hiddenFor+=Tick;
    if(c.shownFor<1)c.shownFor+=Tick;
    for(unsigned i=0;i<c.flying;){
        auto& bit=c.flight[i];
        bit.time+=Tick;
        c.hiddenFor=0;
        if(bit.time<3){bit.sample(collectorPos());++i;continue;}
        for(unsigned j=i+1;j<c.flying;++j)c.flight[j-1]=c.flight[j];
        --c.flying;
        if(!(receivedBits()%8))c.assemble=true;
    }
    if(!assembling&&c.assemble&&!direction&&scene==Free&&!door()&&speaker<0&&
       approachingDoor<0&&player.clip!=Die&&player.clip!=OpenChest&&
       player.grounded&&!player.windup&&!player.pulling()&&!player.freeFall){
        c.assemble=false;c.hiddenFor=3;
        assembling=true;effectTime=rewardLift=0;rewardSpin=-2*c.time;
        player.pose(Victory);player.speed=player.vertical=0;
    }
    if(!assembling)return false;
    effectTime+=Tick;
    float t=bounded(.6f+effectTime*.25f),u=(1-t*t)*2;
    if(t*t>.5f)rewardSpin+=(1+4*u*u)/30;
    rewardLift+=(.95f-rewardLift)*.05f;
    auto& r=room();
    player.frameIndex=r.atTime(Victory,fminf(effectTime*.9f,r.length(Victory)-.001f));
    if(t>=1&&(effectTime>4.6f||(pressed&(JumpKey|Slow)))){
        assembling=false;
        player.pos.y+=rewardLift;player.departure=player.pos.y;
        player.grounded=false;player.grace=0;player.motion=0;
        player.vertical=.05f*(1-rewardLift/.95f)/Tick;
        player.pose(Jump);
    }
    return true;
}
