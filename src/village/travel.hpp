#pragma once
#include "game.hpp"
#include "footing_ds.hpp"
#include "zoom.hpp"
#include "layout.hpp"
#include "arc_data.hpp"
#include "residents.hpp"
#include "head_turn.hpp"
#ifdef FEZ_LAUNCHER
#include "captions.hpp"
#endif

namespace village {
constexpr int TurnRight=256,TurnLeft=512, Glasses=Slow, InteractKey=1024, TimeSkip=2048;
constexpr unsigned Hour=815, Day=24*Hour;
struct Look {
    bool active=false;
    int yaw=0,pitch=0;
    Vec3 head{};
    glasses::HeadTurn motion{};
    int heading()const{return motion.heading(yaw);}
    int elevation()const{return motion.elevation(pitch);}
};
struct Travel : Session {
    Room house,world;
    ContactBands bands;
    const Pack& pack;
    Stage& bank;
    bool outside=false;
    Look look{};
    // Only the first journey runs in this bank. Plus saves (including
    // returns to the village) live in the campaign's WorldHistory.
    bool hasGlasses=false;
    residents::Patrol patrol[MaxPatrols]{};
    unsigned transitions=0;
    residents::Fx wildlife=residents::Fx::Count;
    Vec3 followPos{};
    float turnShift=0;
    DoorPreview preview{};
    unsigned sun=12*Hour;
    int direction=0,turnTick=0,queued=0,indoorZoom=0,fieldZoom=0;
    // Keep legacy mode IDs in the save. World scale is a device preference.
    unsigned scaleLevel=UnsetZoom;
    void applyScale(unsigned level){
        scaleLevel=level;
        if(level<=LastZoom)zoom=indoorZoom=fieldZoom=Fit;
    }
    int scaleStep(int wide)const{
        if(scaleLevel<=LastZoom)return zoomStep(scaleLevel,wide);
        return zoom==Large?171:zoom==Native?128:wide;
    }
    unsigned wakeStep()const{
        // The bedroom bitmap already has 24 pixels per tile, up to 32 at the last stop.
        return scaleLevel<=LastZoom?(scaleLevel==LastZoom?192:256):zoom==Large?128:256;
    }
    int visit=-1,destination=0,speaker=-1,page=0;
    bool approaching=false;
    float speakerTarget=0;
    unsigned clock=0,collected=0,visited=1,chests=0,toast=0;
    bool unlocked=false;
    unsigned solved=0,anti=0;
    bool hasMap=false,readMap=false,pending=false;
    uint8_t history[16]{};
    Vec3 rewardPos[Homes]{};
    Vec3 tunnelFrom{},tunnelTo{};
    #include "story.inc"
    #include "movement.inc"
#ifdef FEZ_DSI
    // Keep infrequent prologue interactions and room setup compact
    // alongside the SD driver. Restore speed optimization for play.
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
    #include "vase.inc"
#ifdef FEZ_DSI
#pragma GCC pop_options
#endif
    template<class R> static auto initLifts(R& r,int)->decltype(void(r.rotatingStart[0])){
        for(int j=0;j<4;++j)r.rotatingStart[j]=r.movingRange[j+1];
    }
    template<class R> static void initLifts(R&,long){}
    void bindWorld(){
        auto& p=pack;
        world.motions.data=p.table<Motion>(p.motions);
        world.movable.data=p.table<uint32_t>(p.movable);
        memcpy(world.movingRange,p.movingRange,sizeof world.movingRange);
        initLifts(world,0);
        memset(world.offsets,0,sizeof world.offsets);
        memset(world.previousOffsets,0,sizeof world.previousOffsets);
        world.info=p.info;world.maxWidth=p.maxWidth;world.minimumY=p.minimumY;
        memcpy(world.views,p.views,sizeof world.views);
        world.platforms.data=bank.at<Platform>(p.platforms);
        world.climbs.data=p.table<Climbable>(p.climbs);
        world.doors.data=p.table<Door>(p.doors);
        world.bands=&bands;
        world.side=world.front();
    }
#if defined(FEZ_LAUNCHER) && defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os"),target("thumb")))
#endif
    explicit Travel(Stage& arena,const Pack& p) : pack(p),bank(arena) {
        bindWorld();
        pack.load(pack.opening,bank);
        bedroom::bind(house,bank.bytes);
        reset(house);
    }
    static void unbindActors(Room& r){
        r.sprites.data=nullptr;r.frames.data=nullptr;
        r.clips.data=nullptr;r.profiles.data=nullptr;
    }
    ~Travel() {
        unbindActors(world);unbindActors(house);
        house.platforms.data=world.platforms.data=nullptr;
        house.doors.data=world.doors.data=nullptr;
        world.climbs.data=nullptr;world.motions.data=nullptr;world.movable.data=nullptr;
        gomez.cels.data=nullptr;gomez.pixels.data=nullptr;
    }
    bool wakingRoom() const {return !outside&&visit<0;}
    bool door()const{return approachingDoor>=0||Session::door();}
    const Room& room() const {return outside?world:house;}
    const Interior& interior() const {return pack.rooms[visit];}
    int entrance() const {
        int n=player.door(room());
#ifdef FEZ_LAUNCHER
        if(tower()&&n==1)return n;
#endif
        if(n<0||player.carrying||(tower()&&n!=0)||n>Homes)return -1;
        if(n==Homes)return n;
        const auto& d=room().doors[n];
        if(outside&&world.frontAt(d.center(),d.bottom+.55f)>d.depth+1.25f)return -1;
        return n;
    }
    bool atHome() const {return outside && entrance()==int(pack.home);}
    unsigned keysHeld() const {return (chests&1)+(chests>>1)+unsigned(looseKey)-unsigned(unlocked);}
    bool locked(int n) const {
#ifdef FEZ_LAUNCHER
        if(tower()&&n==1)return true; // Consumed by the campaign handoff in play().
#endif
        if(outside&&n==Homes)return !gateOpen;
        return outside&&n>=0&&world.doors[n].key()&&!unlocked&&!keysHeld();
    }
    void selectBands() {
        auto s=room().collision(player.background);
        bands.select(s.data,s.size);
    }
#if defined(FEZ_LAUNCHER) && defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os"),target("thumb")))
#endif
    void enter(bool field,int index=-1) {
        if(index<0)index=visit<0?int(pack.home):visit;
        bool returning=field&&prologue()&&!outside&&visit>=0;
        scene=Free;look={};preview={};approachingDoor=-1;upBuffer=0;
        leaveCollector();
        (outside?fieldZoom:indoorZoom)=zoom;
        outside=field;
        zoom=outside?fieldZoom:indoorZoom;
        direction=turnTick=queued=0;
        speaker=-1;approaching=false;toast=0;
        readMap=pending=false;
        memset(history,0,sizeof history);
        bands.base=nullptr;bands.count=0;
        if(outside) {
            pack.load(pack.field,bank);
            visit=-1;
            world.side=world.doors[index].side;
            gomez.cels.data=pack.table<GomezLibrary::Cel>(pack.heroFrames);
            gomez.pixels.data=pack.table<uint8_t>(pack.heroPixels);
            memcpy(gomez.ranges[flat()],pack.ranges,sizeof pack.ranges);
            memcpy(gomez.duration[flat()],pack.durations,sizeof pack.durations);
            if(flat()){
                // The celebration uses the dressed sprite even in the prologue.
                gomez.ranges[0][WithFez]=pack.ranges[WithFez];
                gomez.duration[0][WithFez]=pack.durations[WithFez];
            }
            if(tower())world.movePlatforms(motionClock*Tick);
        } else {
            visit=index;(prologue()?firstVisits:visited)|=1u<<visit;
            auto& in=interior();
            pack.load(in.data,bank);
            house.info=in.info;house.side=in.door.side;
            house.minimumY=in.minimumY;house.maxWidth=in.maxWidth;
            house.platforms.data=bank.at<Platform>(0);
            house.doors.data=const_cast<Door*>(&in.door);
            memcpy(house.views,in.planes,sizeof in.planes);
            house.bands=&bands;
        }
        selectBandsForEntry();
        reset(room());
        player.pos=room().doorway(outside?index:0);
        player.pose(ExitDoor);
        // An interior borrows the platform buffer. On return restore the
        // vase's contact in the newly decompressed street, not the old slot.
        if(returning){
            vase.contact=world.movable[0];
            vaseContact();
        }else if(field||!prologue())resetVase();
        markGround();centerView();recovery=0;
        bindActors();
        dim=16;
    }
    void selectBandsForEntry() {
        auto s=room().supports();
        bands.select(s.data,s.size);
    }
    unsigned people() const {
        return outside?pack.village.count:!wakingRoom()&&interior().resident.pages?1u:0u;
    }
    const Resident& actor(unsigned i) const {
        return outside?pack.village.people[i]:interior().resident;
    }
    const Roles& roles()const{return outside?pack.village.roles:interior().roles;}
    residents::Game residentsStep(){
        residents::Game npc{room(),player,followPos,patrol,speaker<0?-1:int(actor(speaker).sprite),
                speaker<0?-1:page,transitions,wildlife};
        npc.pendingSpeech=approaching;
        npc.speakerTarget=speakerTarget;
        return npc;
    }
    void bindActors(){
        Room& r=outside?world:house;
        unbindActors(r);
        ++transitions;
        if(!r.profileCount())return;
        auto& table=roles();
        r.sprites.data=bank.at<Sprite>(table.sprites);
        r.profiles.data=bank.at<NpcClips>(table.profiles);
        r.clips.data=bank.at<Sequence>(table.clips);
        r.frames.data=bank.at<Frame>(table.frames);
        for(unsigned i=0;i<r.info.clips;i++){
            float total=0;
            for(unsigned j=0;j<r.clips[i].count;++j)total+=r.frame(i,j).seconds;
            r.duration[i]=total;
        }
        residentsStep().resetNpcs();
    }
    void stroll(){
        if(room().profileCount())residentsStep().updateNpcs(Tick);
    }
    bool gone(unsigned i)const{
        auto slot=actor(i).slot;
        return slot&&patrol[slot-1].action==NpcClips::Gone;
    }
    bool sender(const Resident& a)const{
        return scene==Delivery&&a.kind==Npc&&a.npc==pack.script.elder;
    }
    Vec3 position(unsigned i)const{
        auto& a=actor(i);
        if(sender(a))return {30.4375f-3.9375f*bounded((age*Tick-3)/(pack.script.insertAt-3)),49,10};
        return a.slot?patrol[a.slot-1].pos:a.pos;
    }
    const SpriteFrame& cel(unsigned i)const{
        auto& a=actor(i);
        auto frames=bank.at<SpriteFrame>(outside?pack.village.frames:interior().frames);
        bool talking=(!approaching&&int(i)==speaker)||(scene==Meeting&&a.kind==Npc&&a.npc==pack.script.elder);
        bool walking=sender(a)&&age*Tick>=3&&age*Tick<pack.script.insertAt;
        if(a.slot&&!sender(a)&&!talking&&!gone(i)){
            auto& state=patrol[a.slot-1];
            unsigned clip=room().profiles[a.slot-1].clip[state.action];
            auto first=bank.at<uint16_t>(roles().starts)[clip];
            return frames[first+state.cel(room(),clip)];
        }
        int first=talking?a.talk:walking?a.walk:a.first;
        unsigned duration=talking?a.talkTime:walking?a.walkTime:a.duration;
        auto frame=frames+first;
        unsigned t=(clock+18*i)%duration;
        while(t>=frame->end)++frame;
        return *frame;
    }
    bool flipped(unsigned i)const{
        auto& a=actor(i);
        if(sender(a))return age*Tick>=3;
        if(scene==Meeting&&a.kind==Npc&&a.npc==pack.script.elder)return position(i).x>player.pos.x;
        return a.slot&&patrol[a.slot-1].left;
    }
    void unpack(const SpriteFrame& frame,uint8_t* dst) const {
        auto src=bank.at<uint8_t>(outside?pack.village.pixels:interior().pixels)+frame.offset;
        packed::decode(src+2,src[0]+src[1]*256,dst,frame.w*frame.h);
    }
    int nearby() const {
        if(door()||direction||!player.grounded||player.background||player.hanging>=0||
           player.climbing>=0||player.pulling())return -1;
        auto& r=room();
        float near=1.5f,x=r.across(player.pos),head=player.pos.y+Player::Height*.5f;
        int n=-1;
        for(unsigned i=0;i<people();i++){
            auto& a=actor(i);
            if(!a.pages)continue;
            auto loc=position(i);
            float dx=fabsf(r.across(loc)-x);
            if(dx>near||fabsf(loc.y-head)>1||r.frontAt(x,head)>=r.depth(loc)+1.25f)continue;
            n=int(i);near=dx;
        }
        return n;
    }
    void faceSpeaker(int index) {
        speaker=index;page=0;
        const auto& r=room();
        float u=r.across(position(index)),x=r.across(player.pos),y=player.pos.y,d=r.depth(player.pos);
        // Keep the two sprites apart only when the ground continues at the
        // same depth. Never move a player across a wall or off a ledge.
        player.speed=player.vertical=player.runTime=0;
        auto supported=[&](float goal){
            for(int j=1;j<=6;j++){
                float next=x+(goal-x)*j/6;
                auto ground=r.supports().floorAt(next,y-.001f,d,y);
                if(!ground||fabsf(ground->y-y)>.01f||fabsf(d-ground->depth)>ground->halfDepth()||
                   r.frontAt(next,y+.5f)>d+.5f)return false;
            }
            return true;
        };
        if(fabsf(u-x)<1&&u!=x){
            float span=u<x?1.125f:-1.125f;
            speakerTarget=u+span;
            if(!supported(speakerTarget))speakerTarget=u-span;
            if(supported(speakerTarget)){
                approaching=true;player.left=speakerTarget<x;
                player.pose(Walk);
                return;
            }
        }
        player.left=u<r.across(player.pos);
        player.pose(Idle);
    }
    void walkToSpeaker(){
        auto& r=room();
        float x=r.across(player.pos),delta=speakerTarget-x;
        if(fabsf(delta)>.01f){
            player.left=delta<0;
            player.moveHorizontal(player.left?-.75f:.75f,Tick);
            float step=fminf(fabsf(player.speed)*Tick,fabsf(delta));
            float next=player.sweep(r.supports(),x,x+(delta<0?-step:step));
            player.pos=r.point(next,player.pos.y,r.depth(player.pos));
            player.timer+=Tick*(player.runTime>.2f?1.25f:1);
            player.frameIndex=r.atTime(Walk,player.timer);
            if(player.speed&&next!=x)return;
        }else{
            player.pos=r.point(speakerTarget,player.pos.y,r.depth(player.pos));
            player.hugWalls(r);
        }
        approaching=false;player.runTime=player.speed=0;
        player.left=r.across(position(speaker))<r.across(player.pos);
        player.pose(Idle);
    }
    const Line& speech() const {
        return pack.get<Line>(pack.pages)[actor(speaker).firstPage+page];
    }
    int chest() const {
        if(door()||direction||!player.grounded||player.background)return -1;
        if(prologue()||tower())return -1;
        int id=outside?0:room().info.location==Parlor?1:-1;
        if(id<0||(chests&(1u<<id)))return -1;
        auto& c=pack.keys[id];auto& r=room();
        if(r.side!=c.side||fabsf(r.across(c.pos)-r.across(player.pos))>=1||
            (r.panorama()&&fabsf(r.depth(c.pos)-r.depth(player.pos))>=4)||
            fabsf(c.pos.y-player.pos.y-.46875f)>=1)return -1;
        return id;
    }
    bool tunnel(Vec3* to=nullptr) const {
        if(room().info.location!=Parlor||!player.grounded||direction||door())return false;
        const auto& r=room();auto& t=pack.fireplace;
        auto at=player.pos;float u=r.across(t.center()),d=r.depth(at);
        if(!(t.mask&(1u<<r.side))||at.y<t.low.y-.01f||at.y>=t.high.y||
           fabsf(r.across(at)-u)>.5f*fabsf(r.across(t.high)-r.across(t.low))||
           d<r.depth(t.center()))return false;
        float z=-d;
        for(auto& tile:r.supports(r.side^2))
            if(tile.solid()&&-u>=tile.lo&&-u<tile.hi&&fabsf(tile.y-at.y)<.05f)
                z=fmaxf(z,tile.depth);
        if(-z>=r.depth(t.center()))return false;
        if(to)*to=r.point(u,at.y,-z);
        return true;
    }
    // Drawing only. The simulation, collision queries and journal keep
    // using the resident camera and the original tick counts.
    const Pack* extraView=nullptr;
    int extraPose=-1;
    int viewTop()const{return row((dotScene()||scene==Delivery?cameraPos:followPos).y)-96;}
    int viewBand()const{return outside?arc::bandFor(viewTop()):0;}
    const Pack& art()const{return extraView?*extraView:pack;}
    int screenPose()const{return extraPose>=0?extraPose:2*angle();}
    int drawIndex()const{return extraView?arc::Slot:screenPose()/2;}
    int angle() const {
        if(outside)return (int(room().side)*Steps+direction*pack.turn[turnTick]+Angles)%Angles;
        int pose=direction==2?pack.crossing[turnTick]:direction*pack.interiorTurn[turnTick];
        return (int(room().side)*InsideSteps+pose+Poses)%Poses;
    }
    void finishTurn() {
        auto& r=outside?world:house;
        auto& p=player;
        footing::turnSupport(r,p,direction,p.pos);
        r.side=(int(r.side)+direction+4)%4;
        direction=turnTick=0;
        p.speed=0;
        p.determineBackground(r);
        if(p.climbing>=0||p.hanging>=0) p.rotateGrip(r);
        if(p.climbing<0&&p.hanging<0)p.hugWalls(r);
        selectBands();
        if(!p.grounded)return;
        // A projected tile may share the same screen position without
        // being the physical surface Gomez stood on before the turn.
        float sign=p.background?-1.f:1.f;
        float u=sign*r.across(p.pos),d=sign*r.depth(p.pos);
        auto plane=r.collision(p.background);
        bool supported=plane.rider(p.motion,u,p.pos.y,d)!=nullptr;
        if(!supported)for(const auto& t:plane.contacts(u-Player::Radius,u+Player::Radius)) {
            if(t.solid() && fabsf(p.pos.y-t.y)<.001f &&
               u>=t.lo-Player::Radius && u<=t.hi+Player::Radius &&
               fabsf(t.depth-d)<=t.halfDepth()+.25f && plane.supportsFeet(t,u,d)) {
                p.pos.y=t.y; p.motion=t.motion; p.surface=t.surface; supported=true; break;
            }
        }
        p.grounded=supported;
        if(!supported){p.departure=p.pos.y;p.motion=0;}
        p.pose(supported?Idle:Jump);
    }
    // A matching screen coordinate is insufficient when a solid wall
    // separates the item from the player on the depth axis.
    bool blocked(Vec3 bit) const {
        auto& r=room();
        float x=r.across(player.pos),y=player.pos.y+Player::Height/2,z=r.depth(player.pos);
        float u=r.across(bit),w=r.depth(bit);
        if(fabsf(z-w)<.001f)return false;
        for(auto& t:r.supports().window(fminf(x,u),fmaxf(x,u),fminf(y,bit.y),fmaxf(y,bit.y))) {
            if(!t.active()||t.thin()||t.maskOnly())continue;
            float enter=.001f,exit=.999f;
            auto hit=[&](float a,float b,float low,float high){
                if(fabsf(a-b)<.0001f)return a>=low&&a<high;
                float lo=(low-a)/(b-a),hi=(high-a)/(b-a);
                enter=fmaxf(enter,fminf(lo,hi));exit=fminf(exit,fmaxf(lo,hi));
                return enter<exit;
            };
            if(hit(z,w,t.depth-t.halfDepth(),t.front())&&hit(x,u,t.lo,t.hi)&&
               hit(y,bit.y,t.bottom(),t.y))return true;
        }
        return false;
    }
    bool visibleBit(unsigned i) const {
        if(prologue())return false;
        if(outside?i>=(tower()?8u:4u):wakingRoom()||int(i)!=interior().fragment)return false;
        return !(bits()&(1u<<i))&&(direction||(pack.bits[i].side&(1u<<room().side)));
    }
    bool paperVisible() const {return !hasMap&&room().info.location==Boiler;}
    bool rewardVisible() const {return visit>=0&&((solved&~anti)&(1u<<visit));}
    Vec3 floating(const Item& item) const {
        auto p=item.kind==AntiCube?rewardPos[visit]:item.pos;
        // 0.1 unit at pi radians per second, with the original instance order.
        unsigned phase=(clock%2000)*272/125+(item.variant>>2)*285;
        p.y+=pack.spin[phase&255].sine*(.1f/4096);
        if(item.kind==TreasureMap)p.y+=.5f;
        return p;
    }
#if defined(FEZ_LAUNCHER) && defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os","no-tree-loop-distribute-patterns"),target("thumb")))
#endif
    void pattern(int pressed) {
        if(visit<0||!interior().pattern.length||(solved&(1u<<visit)))return;
        auto& s=interior().pattern;
        auto& r=room();
        if(pending&&!direction&&!queued){
            auto p=interior().reward.pos;
            float front=r.frontAt(r.across(p),p.y);
            if(front>-999)p=r.point(r.across(p),p.y,front+(r.side<2?2.f:1.f));
            auto clamp=[](float v,float hi){return fmaxf(.5f,fminf(hi-.5f,v));};
            rewardPos[visit]={clamp(p.x,r.info.width),clamp(p.y,r.info.height),clamp(p.z,r.info.depth)};
            solved|=1u<<visit;pending=false;
            return;
        }
        if(pending||!pressed)return;
        int code=pressed&JumpKey?64:pressed&TurnRight?32:pressed&TurnLeft?16:
                 pressed&Right?8:pressed&Left?4:pressed&Down?2:pressed&Up?1:0;
        if(!code)return;
        for(unsigned j=1;j<sizeof history;++j)history[j-1]=history[j];
        history[sizeof history-1]=code;
        for(unsigned j=0;j<s.length;++j)if(history[sizeof history-s.length+j]!=s.code[j])return;
        if(s.sides&&!(s.sides&(1u<<r.side)))return;
        float x=r.across(player.pos),y=player.pos.y+Player::Height*.5f+(player.pulling()?.5f:0);
        float a=r.across(s.low),b=r.across(s.high);
        if(x<fminf(a,b)||x>fmaxf(a,b)||y<s.low.y||y>s.high.y)return;
        float sign=player.background?-1.f:1.f;
        auto solid=r.collision(player.background).nearest(sign*x,y);
        if(!solid||solid->front()<fmaxf(sign*r.depth(s.low),sign*r.depth(s.high))-.25f)
            pending=true;
    }
#if defined(FEZ_LAUNCHER) && defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os"),target("thumb")))
#endif
    void pickup() {
        auto& r=room();
        auto touches=[&](const Item& item){
            auto p=floating(item);
            if(fabsf(r.across(p)-r.across(player.pos))>=.75f||
               fabsf(p.y-player.pos.y-Player::Height*.5f)>=.75f||
               blocked(item.kind==AntiCube?rewardPos[visit]:item.pos))return false;
            return player.background?fabsf(r.depth(p)-r.depth(player.pos))<=1.f:
                r.depth(p)+1>=r.frontAt(r.across(player.pos),player.pos.y+Player::Height*.5f);
        };
        if(prologue()){
            if(outside&&!looseKey&&touches(pack.keys[0])){looseKey=true;toast=130;}
            return;
        }
        if(paperVisible()&&touches(pack.paper))hasMap=readMap=true;
        if(rewardVisible()&&touches(interior().reward))anti|=1u<<visit;
        unsigned face=r.side^(player.background?2u:0u);
        for(unsigned i=outside?0:4;i<8;i++) {
            if(outside?i>=(tower()?8u:4u):int(i)!=interior().fragment)continue;
            auto& bit=pack.bits[i];
            if((bits()&(1u<<i))||!(bit.side&(1u<<face)) ||
               fabsf(r.across(bit.pos)-r.across(player.pos))>.56f)continue;
            auto y=floating(bit).y;
            if(y<player.pos.y-.2f||y>player.pos.y+1.23f)continue;
            if(!blocked(bit.pos)&&!collector.assemble&&!assembling&&
               collector.flying<8&&(!collector.flying||totalBits()%8)){
                (tower()?towerBits:collected)|=1u<<i;
                takeBit(floating(bit));
            }
        }
    }
    Axis basis() const {
        if(extraView)return extraView->axis[arc::Slot];
        return outside?pack.axis[drawIndex()]:pack.insideAxis[drawIndex()];
    }
    bool canInspect()const{
        return hasGlasses&&!prologue()&&!wakingRoom()&&!door()&&!direction&&!assembling&&
               speaker<0&&player.grounded&&player.hanging<0&&player.climbing<0&&
               !player.carrying&&!player.pulling()&&player.clip!=OpenChest;
    }
    void startLook() {
        const auto& r=room();
        look={true,int(r.side*64),0,player.pos};
        unsigned zoom=r.zoom();
        look.head.y+=Player::Height*.5f+.3f+.075f*(4.f/float(zoom?zoom:2)-.3f);
        int n=player.door(r);
        if(n>=0&&!player.background) {
            float front=r.doors[n].gateDepth()+.502f;
            if(r.depth(look.head)<front)look.head=r.point(r.across(look.head),look.head.y,front);
        }
    }
    // Mirror Game::updatePreview. Use the local destination number so
    // both renderers share the same atlas entry in the language archive.
#if defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os"),target("thumb")))
#endif
    void updatePreview(){
        auto& d=preview;
        if(!dotDone||flat()||wakingRoom()||scene!=Free||look.active||readMap||door()||speaker>=0){
            d.node=-1;d.scale=0;d.travel=0;d.offset={};return;
        }
        auto& p=player;auto& r=room();
        int i=entrance(),target=-1;
        if(!direction&&i<0)d.skip=false;
        if(!direction&&i>=0&&(p.clip==Idle||p.clip==Walk||p.clip==Run||p.clip==Teeter||
                p.glancing()||p.specialIdle()||p.landing)){
            if(outside&&r.doors[i].key()&&!unlocked&&keysHeld())target=-2;
            else if(!d.skip&&!locked(i)){
                if(!outside||(tower()&&i==0))target=World;
                else if(!tower()&&i==Homes&&towerSeen)target=Tower;
                else if(!tower()&&i<Homes&&(visited&(1u<<i)))target=pack.rooms[i].info.location;
            }
        }
        bool hidden=!d.visible(),show=target!=-1;
        d.node=target;
        if(hidden&&!show)return;
        Vec3 origin=p.pos;origin.y+=Player::Height*.5f;
        if(hidden)d.center=origin;
        d.time+=Tick;d.phase+=Tick*(1+.5f*sinf(clock*Tick/3));
        d.offset=mix(d.offset,r.point(p.left?-1.5f:1.5f,0,0),.05f);
        Vec3 right=r.point(1,0,0);
        float x=1.25f*d.offset.x+.1f*cosf(d.phase)*right.x;
        float z=1.25f*d.offset.z+.1f*cosf(d.phase)*right.z;
        float y=Player::Height*.75f+.5f+.1f*sinf(2*d.phase);
        d.travel=bounded(d.travel+(show?20.f:-20.f)*Tick/sqrtf(x*x+y*y+z*z));
        Vec3 goal{origin.x+x,origin.y+y,origin.z+z};
        d.center=mix(d.center,mix(origin,goal,d.travel),show?.2f:.05f);
        float size=target>=0?2.f:show?1.f:.75f;
        d.scale+=(size*d.travel-d.scale)*(show?.1f:.075f);
        if(!d.visible()){d.scale=0;d.offset={};}
        else dotLight.step(Tick,0);
    }
    unsigned char layerShade=0;
    unsigned upBuffer=0;
    void advance(int keys,float lookX=0,float lookY=0){
        stepGame(keys,lookX,lookY);
        layerShade=footing::layerStep(door()?0:layerShade,player);
        follow(lookX,lookY);
#if defined(FEZ_LAUNCHER)||defined(FEZ_TEST_PREVIEW)
        updatePreview();
#endif
    }
#ifdef FEZ_LAUNCHER
    __attribute__((optimize("Os")))
#endif
    void stepGame(int keys,float lookX=0,float lookY=0) {
        wildlife=residents::Fx::Count;
        int pressed=keys&~last;
        if(readMap){
            if(pressed&(Slow|JumpKey|TimeSkip|Zoom|Restart))readMap=false;
            last=keys;return;
        }
        ++clock;
        if(++sun>=Day)sun=0;
        if(recovery){--recovery;dim=(11*recovery+12)/25;}
        if(!look.active&&updateCollector(pressed)){last=keys;return;}
        if(player.clip==Die){
            player.timer+=Tick;
            if(player.timer>=room().length(Die))respawn();
            else player.frameIndex=room().atTime(Die,player.timer);
            last=keys;return;
        }
        if(approachingDoor>=0){walkToDoor();last=keys;return;}
        if(direct(pressed)){last=keys;return;}
        if(!look.active)gate();
#ifndef FEZ_LAUNCHER
        if(pressed&TimeSkip){
            if(!look.active&&hasMap&&room().info.location==Boiler&&!direction&&!door()){
                readMap=true;last=keys;return;
            }
            sun=(sun+3*Hour)%Day;
        }
#endif
        if(look.active){
            stroll();
            if(pressed&(Glasses|JumpKey|Restart|Zoom))look.active=false;
            else if(lookX||lookY)look.motion.turn(look.yaw,look.pitch,lookX,lookY);
            else look.motion.turn(look.yaw,look.pitch,!!(keys&Right)-!!(keys&Left),!!(keys&Up)-!!(keys&Down));
            last=keys;return;
        }
        if(toast)--toast;
        // Choose the resident from the frame the player actually saw.
        // Two patrols can cross between sampling B and updating the AI.
        int addressed=(pressed&Slow)&&!player.carrying&&
            speaker<0&&!wakingRoom()?nearby():-1;
        if(addressed<0&&(pressed&Glasses)&&!(pressed&(JumpKey|InteractKey|Restart|Zoom))&&canInspect()){
            startLook();last=keys;return;
        }
        if(!wakingRoom()&&!door()&&!direction&&addressed<0)stroll();
        if(pressed&Restart) {
            memset(history,0,sizeof history);pending=false;
            direction=turnTick=queued=0;
            speaker=-1;approaching=false;toast=0;
            if(outside)world.side=world.doors[pack.home].side;
            else house.side=house.front();
            if(!wakingRoom())selectBandsForEntry();
            reset(room());
            if(!wakingRoom()){
                player.pos=room().doorway(outside?pack.home:0);
                player.pose(Idle);markGround();centerView();
            }
            last=keys;
            return;
        }
        if(player.clip==OpenChest) {
            elapsed+=Tick;
            // The original holds the final pose for a long reward cutscene.
            // Here the key appears immediately and control returns in a second.
            if(elapsed>=1)player.pose(Idle);
            else player.frameIndex=room().atTime(OpenChest,elapsed*room().length(OpenChest));
            last=keys;return;
        }
        if(direction==2) {
            float remaining=1-bounded(++turnTick*(Tick/.675f));
            player.pos=mix(tunnelFrom,tunnelTo,1-remaining*remaining);
            if(turnTick==40)finishTurn();
            last=keys;return;
        }
        if(speaker>=0) {
            if(approaching){walkToSpeaker();last=keys;return;}
            if((pressed&(JumpKey|Slow))&&!advancePage(page,actor(speaker).pages,speech().source)) {
                speaker=-1;page=0;
            }
            last=keys;return;
        }
        if(flat()&&!door()&&handleVase(keys,pressed)){
            last=keys;return;
        }
        if(!wakingRoom()&&!door()) {
            pattern(pressed);
            if(addressed>=0) {
                faceSpeaker(addressed);
                last=keys;return;
            }
            int dir=((pressed&TurnRight)!=0)-((pressed&TurnLeft)!=0);
            if(prologue())dir=0;
            if(direction) {
                if(dir)queued=dir;
            } else if((dir||queued)&&player.turnAllowed()) {
                direction=dir?dir:queued;queued=0;
                turnShift=outside?footing::turnShift(world,player,direction,followPos):0;
            }
            if(direction) {
                last=keys;
                if(++turnTick>=27) finishTurn();
                return;
            }
        }
        bool leave=player.clip==EnterDoor;
        bool rear=player.background;
        if(!door())lifts();
        if((pressed&InteractKey)&&!door()){
            int box=chest();
            if(box>=0) {
                chests|=1u<<box;toast=130;
                player.speed=player.vertical=0;player.pose(OpenChest);elapsed=0;
                last=keys;return;
            }
        }
        // Accept an early press on the approach, including the wake-up
        // animation. Holding Up through a crossing must not reverse it.
        if((door()&&player.clip!=ExitDoor)||(keys&JumpKey)||player.carrying||
           player.climbing>=0||player.hanging>=0)upBuffer=0;
        else if((!outside&&(wakingRoom()||player.clip==Wakeup)&&(keys&Up))||
                (prologue()&&(pressed&Up)))upBuffer=12;
        else if(upBuffer)--upBuffer;
        if(((pressed&Up)||upBuffer)&&!(keys&JumpKey)&&!door()&&player.clip!=Wakeup) {
            int n=entrance();
            if(n<0&&!(keys&(Left|Right|JumpKey))&&tunnel(&tunnelTo)){
                tunnelFrom=player.pos;
                player.speed=player.vertical=0;player.pose(Idle);
                turnTick=queued=0;direction=2;last=keys;return;
            }
            if(n>=0&&!locked(n)){
                upBuffer=0;destination=outside?n:visit;
                approachingDoor=n;
                walkToDoor();last=keys;return;
            }
        }
        tick(room(),keys,false,lookX,lookY);
        if(flat()&&vase.phase==Handling::Holding){
            if(player.freeFall){releaseVase(false);vase.phase=Handling::None;}
            else carryVase(Tick);
        }
        if(leave&&player.clip==ExitDoor){
            if(wakingRoom()&&swap&&!delivered)startDelivery();
            else if(tower())changeLevel(World,Homes);
            else if(outside&&destination==Homes)changeLevel(Tower,0);
            else enter(!outside,destination);
        }
        else if(!wakingRoom()&&rear!=player.background)selectBands();
        // The letter camera hands off without a fade. Later visits
        // fade in just like the other houses.
        if(flat()&&player.clip==ExitDoor&&segment==16&&destination<0)dim=0;
        if(swap&&outside&&!door()&&!flat()&&scene==Free){
            if(tower()&&!towerSeen){
                scene=Talk;age=scriptPage=0;dotYaw=0;dotCenter=to=cameraPos=dot=anchor();
            }else if(!tower()&&!dotDone)startDot();
        }
        afterMove();
        if(!wakingRoom()&&!door()&&!player.freeFall&&scene==Free)pickup();
    }
};
}
