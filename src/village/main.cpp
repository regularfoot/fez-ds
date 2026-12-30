#include "view.hpp"
#include "terrain.hpp"
#ifdef FEZ_LAUNCHER
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
#include "map.hpp"
using namespace village;

#include "sound.hpp"
#include "progress.hpp"
#ifdef FEZ_LAUNCHER
#include "bridge.hpp"
#include "arc.hpp"
#include "translations.hpp"
#include "frontend.hpp"
#include "pause.hpp"
#include "satchel.hpp"
#ifndef FEZ_RETAIL
#include "rate.hpp"
#include "../dsi/perf.h"
#endif
#endif
#include "gpu.hpp"
#ifdef FEZ_LAUNCHER
#pragma GCC pop_options
#endif
static union {
    Field field;
    Geometry geometry;
};
#include "sky.hpp"
static SkyPage sky;
static bool paletteChanged;
static int skyAngle;
static void background(const Travel& g,const Lens* view,bool force,Pixel* staging=nullptr) {
    if(!g.outside)return;
    static int lastX,lastY;
    static unsigned colorTime=~0u;
    auto anchor=g.dotScene()||g.scene==Travel::Delivery?g.cameraPos:g.followPos;
    int x=g.basis().x(anchor),y=row(anchor.y);
    if(!force&&skyAngle==g.screenPose()&&lastX==x&&lastY==y&&g.clock-sky.stamp<3)return;
    lastX=x;lastY=y;
    skyAngle=g.screenPose();
    sky.stamp=g.clock;
    unsigned time=(g.room().info.location<<16)|(g.sun>>3);
    if(time!=colorTime){
        sky.colors(g.pack.weather,g.sun);
        paletteChanged=true;colorTime=time;
    }
    sky.page^=1;
    sky.paint(staging?staging:reinterpret_cast<volatile Pixel*>(0x06020000+sky.page*65536),g,view);
}
static void presentSky(){
    auto pal=reinterpret_cast<volatile Pixel*>(0x05000000);
    if(paletteChanged){
        for(int i=1;i<=248;i++)pal[i]=sky.palette[i];
        paletteChanged=false;
    }
    IO16(0x0400000c)=0x4881|(sky.page<<10);
}
#ifdef FEZ_LAUNCHER
// Initialised by launcher.s. After reading the first bank the same memory
// holds the normal menu buffers, then the active room.
extern "C" Stage stage;
static_assert(sizeof(Stage)==308*1024);
// Give the journal and the largest card decoder space to nest on the
// 48 KiB ARM9 stack. Reconstruct the cache on every launcher handoff.
inline void* operator new(size_t,void* p)noexcept{return p;}
alignas(Foley) static unsigned char audioMemory[sizeof(Foley)];
#else
static Stage stage;
#endif
static unsigned hudKey(const Travel& g,int entry,int npc,int chest) {
#ifndef FEZ_LAUNCHER
    if(g.scene!=Travel::Free)return 0xa0000000u|(g.scene<<20)|(g.scene==Travel::Reading?g.age/4:g.scriptPage);
    if(g.flat()&&g.speaker<0)return 0x70000000u|(g.letterNearby()<<1)|(g.mailRead<<2)|(g.elderNearby()<<3)|(npc>=0)|(g.looseKey<<4)|
        (g.vaseNearby()<<5)|(g.player.carrying<<6);
    if(g.readMap)return 0x90000000u;
    if(g.speaker>=0&&!g.approaching)return 0x80000000u+unsigned(g.speaker*32+g.page);
    return unsigned(g.room().info.location)|(unsigned(entry+1)<<4)|(unsigned(npc>=0)<<8)|
        (unsigned(chest>=0)<<9)|(unsigned(g.door()||g.direction)<<10)|(unsigned(g.toast!=0)<<11)|
        (g.bits()<<12)|(g.visited<<20)|(unsigned(g.player.hanging>=0)<<29)|(unsigned(g.tunnel())<<30);
#else
    (void)entry;(void)npc;(void)chest;
    if(g.mediaError||g.saveError)return 0xeeee0000|g.mediaError;
    if(!g.dotDone)return 0;
    return unsigned(g.room().info.location)|(g.visited<<6)|(g.receivedBits()<<15)|
        (unsigned(g.readMap)<<23)|(g.keysHeld()<<24)|(unsigned(g.hasMap)<<26)|
        (g.awardedGold()<<27);
#endif
}
#ifdef FEZ_LAUNCHER
#if defined(__arm__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#pragma GCC target ("thumb")
#endif
static void dashboard(const Travel& g,RegionMap& c){
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
    Interval redraw(elapsedFrame.lower);
#endif
    if(g.saveError||g.mediaError||!g.dotDone){
        cards::clear(c.p);
        if((g.mediaError||g.saveError)&&
           !cards::stamp(c.p,g.mediaError?cards::AreaWarning:cards::SaveWarning,0,77))
            c.text(128,85,u"SD !",65535,true);
        return;
    }
    unsigned bits=g.receivedBits(),gold=g.awardedGold();
    cards::counters(c,bits-8*gold,gold,__builtin_popcount(g.anti),g.keysHeld(),g.readMap?1:-1);
    if(g.readMap)return;
    unsigned n=g.tower()||!g.outside?1:Homes;
    cards::region(c.p,n,[&](unsigned j,int x,int y,int size){
        bool here=j==n;
        unsigned k=g.tower()?(here?Homes:0):g.outside?j:(here?g.visit:Homes);
        bool seen=here||!g.outside||g.tower()||(g.visited&(1u<<k));
        c.node(k,x,y,size,seen,here);
    });
}
static void speech(const Travel& g){
    static unsigned old=~0u,spokenAt=0;
    auto& layer=cards::top;
    if(g.scene==Travel::Reading){
        layer.letter(largeHints(),g.age/4);
        return;
    }
    bool story=g.scene==Travel::Meeting||g.scene==Travel::Talk;
    if(story||(g.speaker>=0&&!g.approaching)){
        const auto& line=story?g.line():g.speech();
        // The summit trigger spans the platform. Follow the actual NPC,
        // whose pose and facing can change during the conversation.
        int actor=g.speaker;
        if(g.scene==Travel::Meeting)for(unsigned j=0;j<g.people();++j)
            if(g.actor(j).kind==Npc&&g.actor(j).npc==g.pack.script.elder){actor=int(j);break;}
        Vec3 pos=actor>=0?g.position(actor):g.player.pos;
        auto target=cards::captions.page(line.source);
        if(old!=target){old=target;spokenAt=g.clock;}
        int x=128+(g.basis().x(pos)-field.left-128)*256/field.step;
        int feet=96+(row(pos.y)-field.top-96)*256/field.step;
        if(g.scene==Travel::Talk){
            auto point=Field::dotScreen(g);x=point.x;feet=point.y;
        }
        int height=g.scene==Travel::Talk?12:actor>=0?int(g.cel(actor).h):15;
        layer.bubble((largeHints()?cards::Big:cards::Dialogue)+old,x,feet-3-height*256/field.step,feet,g.clock-spokenAt>cards::captions.local.delay[old]);
        return;
    }
    old=~0u;
    if(g.readMap){
        layer.bubble(cards::MapArt,128,185,192,false,false,true);
        return;
    }
    // The introductory flat village has no lower LCD in the source.
    Label tip=Label::None;
    if(g.scene==Travel::Free&&!g.door()&&!g.direction){
        if(g.flat()&&g.letterNearby())tip=Label::MAIL_2;
        else if(g.nearby()>=0)tip=Label::TALK;
        else if(g.flat()&&g.vaseNearby())tip=Label::PICKUP;
        else if(g.player.hanging>=0)tip=Label::GRAB_LEDGE;
        else if(g.player.climbing>=0)tip=Label::LADDER;
        else if(!g.preview.visible()&&g.entrance()>=0)tip=Label::ENTER_DOOR;
        else if(g.wakingRoom()&&g.player.grounded)tip=Label::JUMP;
    }
    if(tip!=Label::None)layer.bubble((largeHints()?cards::LargeScroll:cards::Scroll)+unsigned(tip),128,50,0,false,false,true);
    else layer.hide();
}
#if defined(__arm__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#endif
static void displayField(bool outside,unsigned page) {
    const unsigned step=field.step;
    if(outside)presentSky();
    IO32(0x04000020)=256; IO32(0x04000024)=0x01000000;
    IO32(0x04000028)=0;IO32(0x0400002c)=0;
    IO16(0x0400000e)=0x6084|(page<<11);
    IO32(0x04000030)=step; IO32(0x04000034)=step<<16;
    IO32(0x04000038)=((field.left&255)<<8)+128*(256-step);
    IO32(0x0400003c)=((field.top&255)<<8)+96*(256-step);
    IO32(0x04000000)=outside?0x10c05:0x10805;
}
static void uploadField(unsigned page){
    // Large turns favour one DMA. Walking normally touches only a few
    // disjoint runs, often around Gomez, NPCs and door openings.
    unsigned cells=0;
    for(unsigned row:field.dirty)cells+=__builtin_popcount(row);
    if(cells<216){
        field.spans([page](unsigned row,unsigned col,unsigned count){
            unsigned offset=row*1024+col*4;
            auto src=reinterpret_cast<const unsigned*>(field.ring)+offset;
            auto dst=reinterpret_cast<volatile unsigned*>(0x06000000)+page*32768+offset;
            for(int j=0;j<8;j++,src+=128,dst+=128)
                for(unsigned x=0;x<count*4;x+=4){
                    dst[x]=src[x];dst[x+1]=src[x+1];dst[x+2]=src[x+2];dst[x+3]=src[x+3];
                }
        });
        for(auto& m:field.dirty)m=0;
        return;
    }
    for(auto& m:field.dirty)m=0;
    IO32(0x040000d4)=reinterpret_cast<unsigned>(field.ring);
    IO32(0x040000d8)=0x06000000+page*131072;
    IO32(0x040000dc)=0x84008000;
    while(IO32(0x040000dc)&0x80000000u){}
}
#if (defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)) && !defined(FEZ_RETAIL)
struct DoorTrace {
    unsigned from=0,to=0,side=0,stage=0,start=0;
    __attribute__((noinline,optimize("Os"),target("thumb")))
    void observe(const Travel& g,unsigned serial){
        if(STORAGE->ready!=DS_READY)return;
        unsigned room=g.room().info.location;
        if(!stage){
            if(g.approachingDoor<0&&g.player.clip!=EnterDoor)return;
            from=room;side=g.room().side;start=g.clock;
            to=g.wakingRoom()?unsigned(Village):g.tower()?unsigned(World):
                !g.outside?unsigned(g.pack.info.location):g.destination==Homes?unsigned(Tower):
                g.pack.rooms[g.destination].info.location;
        }
        unsigned next=!g.door()?(room==to?DoorReady:DoorStopped):
                       room!=from?DoorChanged:g.player.clip==EnterDoor?DoorEnter:DoorBegin;
        if(next==stage)return;
        stage=next>=DoorReady?0:next;
        auto q=DOOR_IPC;
        unsigned h=q->head;
        if(q->error||h-q->tail>=DoorCapacity)return;
        auto& row=q->rows[h%DoorCapacity];
        row.from=from;row.to=to;row.side=side;row.stage=next;row.room=room;
        row.ticks=g.clock-start;row.serial=serial;row.flags=g.saveError|(g.mediaError<<1);
        asm volatile("":::"memory");
        q->head=h+1;
    }
};
#endif
// Keep the event dispatcher small. Terrain and sprites above retain the
// renderer's speed settings and need no extra memory for audio statistics.
#if defined(FEZ_LAUNCHER) && defined(__arm__) && !defined(__clang__)
__attribute__((optimize("Os"),target("thumb")))
#endif
[[noreturn]] static void playGame(unsigned where){
#ifndef FEZ_LAUNCHER
    (void)where;
#endif
    IO16(0x04000304)=0x8203;
    IO8(0x04000240)=0x81;IO8(0x04000241)=0x89;IO8(0x04000242)=0x84;
#ifdef FEZ_LAUNCHER
    bool cold=where==campaign::Cold;
    if(cold){
        // Keep both LCDs black until the first logo or an SD error.
        for(unsigned i=0;i<Area;++i){MAIN[i]=0x8000;SUB[i]=0x8000;}
        // Enable the screens between frames so the first top scanout
        // cannot contain white rows from the launching application.
        while(IO16(0x04000006)<192){}
    }
#endif
#ifdef FEZ_LAUNCHER
    bool firstHome=where==campaign::FirstHome;
#else
    constexpr bool firstHome=false;
#endif
    lcdLevel(0x04000000,firstHome?0x8010:0);
    lcdLevel(0x04001000,firstHome?0x8010:0);
    // Bank D in LCDC mode is a staging page for infrequent UI redraws.
    IO8(0x04000243)=0x80;
    auto buffer=reinterpret_cast<Pixel*>(0x06860000);
    sky.page=0;sky.stamp=~0u;
#ifdef FEZ_LAUNCHER
    auto& audio=*new(audioMemory) Foley{};
#else
    Foley audio;
#endif
    audio.start();
#ifdef FEZ_LAUNCHER
    if(cold){
#ifdef FEZ_DSI
        if(auto index=twl::cache().index)index->reset();
#endif
        profile()=0;volumeLevel()=10;musicLevel()=9;worldZoom()=0;
#ifndef FEZ_RETAIL
        showRate()=0;
#endif
        largeHints()=1; // Match Flow's default reading face, including Geezer's letter.
    }
    bool worldReady=startup::readWorld();
#endif
#if defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)
    // The launcher and the overlay must use the same medium.
    // Keep diagnostics in the resident font even when the file cannot open.
    Eeprom medium;
    unsigned probe=0;
    bool readable=worldReady&&audio.enabled;
#ifdef FEZ_DS_MEDIA
    bool checkSD=card::onSD();
#else
    bool checkSD=true;
#endif
    if(checkSD&&(!readable||!medium.read(0,&probe,sizeof probe))){
        RegionMap reason{buffer,worldReady?world_data:startup::fallback(stage)};
        reason.stars();
        reason.text(128,33,u"FEZ",reason.lit);
        reason.text(128,74,readable?u"ОШИБКА СОХРАНЕНИЯ":u"ОШИБКА ЧТЕНИЯ SD",WHITE,true);
        reason.text(128,98,readable?u"ПРОВЕРЬТЕ ПАПКУ ROMS/SAVES":u"ВКЛЮЧИТЕ РЕЖИМ DSI",WHITE,true);
#ifdef FEZ_DS_MEDIA
        auto fileHint=u"ПРОВЕРЬТЕ ROMS/FEZ-DS.NDS";
#else
        auto fileHint=u"ПРОВЕРЬТЕ ROMS/FEZ-DSI.NDS";
#endif
        reason.text(128,119,readable?u"И ЗАЩИТУ КАРТЫ ОТ ЗАПИСИ":fileHint,WHITE,true);
        blank();copy(MAIN,buffer);copy(SUB,buffer);
        IO16(0x0400006c)=IO16(0x0400106c)=0;
        for(;;)blank();
    }
#endif
#ifdef FEZ_LAUNCHER
    Front front(stage,buffer,audio);
    if(!worldReady||!cards::begin(cold)||
       (where!=campaign::FirstHome&&!front.run(where))||!cards::villageScript()){
        RegionMap reason{buffer,worldReady?world_data:startup::fallback(stage)};
        reason.stars();
        reason.text(128,70,u"ОШИБКА ЧТЕНИЯ МЕНЮ",WHITE,true);
#ifdef FEZ_DSI
        reason.text(128,107,u"ПРОВЕРЬТЕ ФАЙЛ FEZ-DSI.NDS",WHITE,true);
#else
        reason.text(128,107,u"ПРОВЕРЬТЕ ФАЙЛ FEZ-DS.NDS",WHITE,true);
#ifdef FEZ_DS_MEDIA
        if(!checkSD)reason.text(128,129,u"ДЛЯ SD ВКЛЮЧИТЕ РЕЖИМ DSI",WHITE,true);
#endif
#endif
        blank();
        IO16(0x0400000e)=0x4084;
        IO16(0x0400006c)=IO16(0x0400106c)=0;
        copy(MAIN,buffer);copy(SUB,buffer);
        for(;;)blank();
    }
    IO16(0x0400010e)=0;IO16(0x0400010c)=0;
#endif
    Travel game(stage,world_data);
    game.swap=card::load;
    Journal<Eeprom> saves;
    bool resumed=saves.resume(game,firstHome);
#ifdef FEZ_LAUNCHER
    cards::SaveIndicator indicator{saves.notice};
#ifndef FEZ_RETAIL
    DoorTrace doors;
#endif
    if(firstHome){
        game.delivered=game.mailRead=game.met=true;
        game.changeLevel(World,0);
        if(!game.mediaError){
            game.enter(false,game.pack.home);
            game.player.reset(game.house);
            game.markGround();game.centerView();game.dim=0;
            saves.update(game,true);
        }
    }else if(front.saves[profile()].state==2)launch(game,front.startPlus);
    game.applyScale(worldZoom());
    if(game.zoom==Large)game.zoom=Fit;
    if(game.indoorZoom==Large)game.indoorZoom=Fit;
    if(game.fieldZoom==Large)game.fieldZoom=Fit;
    if(firstHome&&!game.mediaError)front.approach(game,&field);
    else if(!resumed)front.approach(game);
    else if(firstHome)IO16(0x0400006c)=IO16(0x0400106c)=0;
    game.last=(~IO16(0x04000130)&1023)|((IO32(0x023e4000)&3)<<10);
#endif
    audio.follow(game,0,true);
    if(!resumed||firstHome)audio.play(Fx::Yawn);
    RegionMap screen{buffer,world_data};
    field.clear();
    BedroomPages pages;
    unsigned pending[32]{};
    unsigned previous=~0u;
#ifdef FEZ_LAUNCHER
    // H + I are already mapped to LCDC when Gpu::start returns. Keep
    // the culling bounds after the face links. A stack allocation here
    // would overlap the ARM7 music ring while decoding the lower map.
    constexpr unsigned visOffset=Geometry::Max*sizeof(uint16_t);
    static_assert(visOffset%alignof(Geometry::Visibility)==0);
    static_assert(visOffset+sizeof(Geometry::Visibility)<=49152);
    auto& visibility=*reinterpret_cast<Geometry::Visibility*>(0x06898000+visOffset);
#else
    static Geometry::Visibility visibility;
#endif
    bool looking=false;
    unsigned actorsAt=0;
#ifdef FEZ_LAUNCHER
    arc::Stream turns;
    turns.begin();
#ifndef FEZ_RETAIL
    Rate rate;
#endif
#if defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)
    auto onPower=[&](){
#ifndef FEZ_RETAIL
        rate.flush();
#endif
        saves.update(game,true);
        return !game.saveError;
    };
    dsiPower::track(onPower);
#endif
#endif
    // Timer 3 counts the 33.514 MHz bus divided by 1024. Keep the 17 ms
    // player step even if a large view or a DMA transfer misses a VBlank.
    IO16(0x0400010c)=0;
    IO16(0x0400010e)=0x83;
    unsigned stamp=0;
#ifdef FEZ_LAUNCHER
    bool towerFirst=!game.towerSeen;
    Stylus stylus;
    bool wake=false;
#endif
    int accumulated=556;
    for(;;) {
#ifdef FEZ_LAUNCHER
        game.extraView=nullptr;game.extraPose=-1;
        if(lidOpened()){
            WAKE9(4,0);
            stylus.cancel();
            wake=true;
            game.last=controller();stamp=IO16(0x0400010c);accumulated=556;
#ifndef FEZ_RETAIL
            rate=Rate{};
#endif
        }
#endif
        unsigned now=IO16(0x0400010c);
        accumulated+=int((now-stamp)&65535);
        stamp=now;
        // Let the non-interactive descent keep time during Dot's initial
        // close-up. Never replay a long batch of inputs into the dialogue.
        bool descent=game.scene==Travel::Spiral;
        int limit=(descent?12:3)*556;
        if(accumulated>limit)accumulated=limit;
        int keys=(~IO16(0x04000130)&1023)|((IO32(0x023e4000)&3)<<10);
        if(accumulated<556&&keys==game.last){blank();continue;}
#ifdef FEZ_LAUNCHER
        if(!game.tower())towerFirst=!game.towerSeen;
        unsigned plan=2*game.room().info.location+unsigned(game.tower()&&towerFirst);
        unsigned hint=0;
        if(game.player.clip==EnterDoor||game.approachingDoor>=0){
            if(game.tower())hint=2*World+1;
            else if(game.outside&&game.destination==Homes)hint=2*Tower+1+unsigned(towerFirst);
            else if(game.outside&&unsigned(game.destination)<Homes)
                hint=2*game.pack.rooms[game.destination].info.location+1;
            else if(!game.outside&&!game.wakingRoom())hint=2*game.pack.info.location+1;
        }
        audio.music.scene(plan,game.sun/Hour,int(game.player.pos.y),game.readMap?35:game.scene==Travel::Free?98:62,hint);
        unsigned edge=keys&~game.last;
        if(wake){
            if(looking){game.last=0;keys=Glasses;edge=0;}
            else if(game.scene==Travel::Free&&!game.readMap)edge=Restart;
            else{
                if(!(edge&Restart)){game.last=keys;blank();continue;}
                wake=false;game.last=keys;accumulated=556;stamp=now;continue;
            }
        }
        bool inventory=game.dotDone&&!game.prologue()&&!game.wakingRoom()&&!game.door()&&
                       !game.direction&&game.speaker<0&&!game.assembling&&game.player.clip!=Die;
        bool map=inventory&&game.towerSeen&&(edge&Zoom)&&!(edge&Restart);
        if(!looking&&game.scene==Travel::Free&&!game.readMap&&
           ((edge&Restart)||map||(inventory&&(edge&TimeSkip)))){
            bool inspect=game.canInspect();
            wake=false;stylus.cancel();
            cards::top.hide();
#ifndef FEZ_RETAIL
            rate.flush();
#endif
            reward::Spark::clear();
            auto beforeLanguage=cards::active.lang.code;
            Pause menu(true,game.prologue(),inspect,inventory,game.zoom==Native?LastZoom:0);
            auto result=Pause::Bag;
            if(edge&Restart)result=menu.run(screen,audio,[&](){
                saves.update(game,true);
                return !game.saveError&&!game.mediaError;
            });
#ifndef FEZ_RETAIL
            rate=Rate{};
#endif
            game.applyScale(worldZoom());
            if(beforeLanguage!=cards::active.lang.code&&!cards::villageScript())game.mediaError=true;
            if(result==Pause::Title)returnMenu(campaign::BackToTitle);
            if(result==Pause::Menu||result==Pause::Slots)
                returnMenu(result==Pause::Menu?campaign::PauseMenu:campaign::PickSlot);
            if(result==Pause::Bag){
                static_assert(sizeof geometry>=(49152+16384+4096)*sizeof(Pixel));
                auto scratch=reinterpret_cast<Pixel*>(&geometry);
                if(map)districtMap(game,audio,screen,scratch);
                else items(game,audio,screen,scratch);
            }
            if(result==Pause::Look)game.startLook();
            if(result==Pause::Skip){game.delivered=game.mailRead=game.met=true;game.changeLevel(World,0);}
            if(!game.wakingRoom()){
                field.clear();skyAngle=-1;sky.stamp=~0u;
            }
            pages.invalidate();previous=~0u;
            game.last=controller();stamp=IO16(0x0400010c);accumulated=556;
            continue;
        }
        if(game.tower()&&game.scene==Travel::Free&&!game.look.active&&!game.door()&&
           !game.direction&&game.speaker<0&&game.entrance()==1&&game.cubes()>=2&&
           (keys&~game.last&Up)&&!(keys&JumpKey)){
#ifndef FEZ_RETAIL
            rate.flush();
#endif
            saves.update(game);
            launch(game);
        }
#endif
        bool wasOutside=game.outside;
        int yaw=game.look.heading(),pitch=game.look.elevation();
        unsigned hour=game.sun/Hour,anti=game.anti;
        unsigned location=game.room().info.location;
        bool gate=game.gateOpen,error=game.saveError;
        do {
            int pressed=keys&~game.last;
#ifdef FEZ_LAUNCHER
            Input pan{};
            stylus.read(pan,game.scene==Travel::Free&&!game.readMap&&game.speaker<0?
                       TouchControls::Look:TouchControls::Off,INPUT_IPC->touch,game.look.active,INPUT_IPC->anchor);
            game.advance(keys,pan.lookX,pan.lookY);
#else
            game.advance(keys);
#endif
#if (defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)) && !defined(FEZ_RETAIL)
            doors.observe(game,saves.previous.serial);
#endif
            audio.follow(game,pressed);
            accumulated-=556;
            if(location!=game.room().info.location||game.look.active!=looking||
               (descent&&game.scene!=Travel::Spiral)){
                stamp=IO16(0x0400010c);
                accumulated=0;
                break;
            }
        }while(accumulated>=556);
        saves.update(game);
#ifdef FEZ_LAUNCHER
        // Resume from the village journal if power is lost during the
        // ceremony. Its temporary campaign must never own this slot.
        if(game.scene==Travel::Gift&&game.flat()&&!game.mediaError&&!game.saveError){
            // Preserve a composited side view in B until the campaign has
            // produced its first frame in A. The old text is already over.
            blank();cards::top.hide();
            IO32(0x04000064)=0x80330000;
            blank();copy(MAIN+65536,buffer);
            lcd(0x04000000);IO16(0x0400000e)=0x4884;
            launch(game,false,true);
            previous=~0u;
        }
#endif
        if(location!=game.room().info.location){
            previous=~0u;field.clear();pages.invalidate();
        }
        if(gate!=game.gateOpen||error!=game.saveError)previous=~0u;
        if(anti!=game.anti)previous=~0u;
        bool changed=hour!=game.sun/Hour||wasOutside!=game.outside||location!=game.room().info.location;
        if(game.look.active){
            bool entering=!looking;
            if(entering){
#ifdef FEZ_LAUNCHER
                if(!turns.restore(game)){
                    game.look.active=false;game.mediaError=true;previous=~0u;
                    continue;
                }
                cards::top.hide();dashboard(game,screen);
#else
                screen.paint(game,-1,-1,-1);
#endif
                // Keep the indoor backdrop and actors on B while textures
                // occupy A. Geometry borrows the ring after this copy.
                if(!game.outside&&!(IO16(0x0400000e)&0x800)){
                    for(auto& bits:field.dirty)bits=~0u;
                    uploadField(1);
                }
                blank();copy(SUB,buffer);
                if(game.outside){
                    // Capture the composited side view in D before using A
                    // for textures. Keep it in B through the whole upload.
                    IO32(0x04000064)=0x80330000;
                    blank();
                    copy(MAIN+65536,buffer);
                    IO32(0x04000030)=256;IO32(0x04000034)=256<<16;
                    IO32(0x04000038)=IO32(0x0400003c)=0;
                    IO16(0x0400000e)=0x4884;
                }else IO16(0x0400000e)=0x6884;
                Gpu::start(game,geometry);
                geometry.prepare(visibility);
                actorsAt=game.clock-3;
                looking=true;
            }
            Lens view(world_data,game.look);
            bool moved=yaw!=game.look.heading()||pitch!=game.look.elevation();
#if defined(FEZ_DSI) && defined(FEZ_LAUNCHER) && !defined(FEZ_RETAIL)
            rate.context(game.room().info.location,game.room().side,PerfLook,false,moved);
            rate.drawing(moved&&!entering,false);
#endif
            auto first=entering&&game.outside?stage.at<Pixel>(FirstSky):nullptr;
            background(game,&view,first||changed||moved||previous!=~0u,first);
            previous=~0u;
            geometry.animate(game);
            unsigned bytes=0;
            if(game.clock-actorsAt>=3){
                actorsAt=game.clock;
                bytes=Gpu::residents(game,geometry);
            }
            Gpu::render(geometry,visibility,game,view,Field::shade(0x7fff,game.outside?SkyPage::light(game.sun):0));
#if defined(FEZ_DSI) && defined(FEZ_LAUNCHER) && !defined(FEZ_RETAIL)
            rate.swapping();
#endif
            blank();
            if(first){
                IO32(0x040000d4)=reinterpret_cast<unsigned>(first);
                IO32(0x040000d8)=0x06020000+sky.page*65536;
                IO32(0x040000dc)=0x84000000|(256*192/4);
                while(IO32(0x040000dc)&0x80000000u){}
            }
            Gpu::showResidents(game,bytes);
            if(game.outside)presentSky();
            IO32(0x04000000)=game.outside?0x1050d:0x1010d;
#if defined(FEZ_LAUNCHER) && !defined(FEZ_RETAIL)
#ifdef FEZ_DSI
            rate.viewpoint(view.pos,game.look.heading(),game.look.elevation());
#endif
            rate.present(entering);
#endif
            continue;
        }
        bool returning=looking&&game.outside;
        if(looking){
            if(!returning)Gpu::stop(false);
            field.clear();previous=~0u;looking=false;
        }
#if defined(FEZ_DSI) && defined(FEZ_LAUNCHER) && !defined(FEZ_RETAIL)
        if(!returning){
            const auto& player=game.player;
            rate.world(game.room().info.location,game.room().side,game.readMap?PerfMap:
                         game.scene==Travel::Free?PerfPlay:PerfStory,player.speed!=0,game.direction!=0);
            rate.drawing(!game.direction&&!game.door()&&!game.dim&&
                         player.hanging<0&&player.climbing<0&&(!player.grounded||player.speed!=0),
                         !player.grounded);
        }
#endif
#ifdef FEZ_LAUNCHER
        turns.select(game);
#ifdef FEZ_DSI
        turns.prepare(game);
#endif
#endif
        background(game,nullptr,changed||previous==~0u);
        if(game.wakingRoom()){
            pages.prepare(game.house,game,*stage.at<Metadata>(images*Area*sizeof(Pixel)),
                          backdrop(game.zoom,stage.bytes));
        }else field.draw(game,&sky);
        unsigned page=0;
        if(!game.outside&&!game.wakingRoom()){
            // Indoors the sky bank is free. Update the hidden page with
            // both frames' changes before flipping it into view.
            page=(IO16(0x0400000e)&0x800)?0:1;
            for(unsigned j=0;j<32;j++){
                unsigned mask=field.dirty[j];
                field.dirty[j]|=pending[j];pending[j]=mask;
            }
            uploadField(page);
        }
        int entry=game.entrance(),npc=game.nearby(),box=game.chest();
        unsigned key=hudKey(game,entry,npc,box);
#ifdef FEZ_LAUNCHER
        if(!returning&&previous!=key)dashboard(game,screen);
#else
        if(!returning&&previous!=key)screen.paint(game,entry,npc,box);
#endif
#if defined(FEZ_DSI) && defined(FEZ_LAUNCHER) && !defined(FEZ_RETAIL)
        if(!returning)rate.swapping();
#endif
        if(returning)Gpu::stop(true);
        else blank();
        IO16(0x0400006c)=game.dim?0x8000|game.dim:0;
        if(!game.wakingRoom()){
            displayField(game.outside,page);
            if(game.outside)uploadField(0);
        }
        else {
            int mx=screenX(game.house,game.house.across(game.player.pos),scales[layer(game.zoom)]);
            pages.show(game.zoom,mx,game.wakeStep());
            IO32(0x04000000)=0x10805;
        }
        // The dashboard scratch page in D still contained 3D textures
        // while we built this frame. Keep the intact lower LCD for this
        // swap and redraw it on the next pass with D mapped to the CPU.
        if(returning){previous=~0u;continue;}
        if(previous!=key)copy(SUB,buffer);
#ifdef FEZ_LAUNCHER
        reward::Spark::show();
        speech(game);
        indicator.show(saves.notice,!game.dim&&!game.door()&&!game.readMap);
#ifndef FEZ_RETAIL
#ifdef FEZ_DSI
        rate.angle(game.screenPose());
#endif
        rate.present(previous!=key);
#endif
#ifdef FEZ_WAKE_DIAG
        if(WAKE_TRACE->arm9==12)WAKE_TRACE->arm9=13;
#endif
#endif
        previous=key;
    }
}
extern "C" [[noreturn]] void play(){playGame(0);}
#ifdef FEZ_LAUNCHER
// The running campaign replaces RAM from its entry up. Restore the
// remaining code, ROM index and resident error font before reusing them.
// playGame reads the first scene separately, without a new cold splash.
extern "C" unsigned char boot_data[],boot_image_end[];
extern "C" [[noreturn]] void restoreLauncher(campaign::MenuEntry where){
#if defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)
    dsiPower::clear();
#endif
    IO16(0x0400006c)=IO16(0x0400106c)=0x8010;
    IO16(0x0400010e)=0;
    for(unsigned i=0;i<6;i++)Sound::send(i,0,1);
    Music::reset();
    // Clearing BSS drops the menu images. Reload their initialized cache
    // keys as well, even when the entire launcher fits below Entry.
    unsigned start=reinterpret_cast<unsigned>(boot_data);
    if(start>campaign::Entry)start=campaign::Entry;
    unsigned end=reinterpret_cast<unsigned>(boot_image_end);
    unsigned bytes=(end-start+511)&~511u;
    for(int tries=0;tries<2;tries++){
        if(card::read(card::ProgramOffset+start-0x02000000,reinterpret_cast<void*>(start),bytes)){
            // The first scene and temporary Stage bytes will be refilled.
            memset(world_end,0,0x023d0000-reinterpret_cast<unsigned>(world_end));
            playGame(where);
        }
    }
    IO16(0x0400006c)=IO16(0x0400106c)=0;
    for(unsigned i=0;i<Area;i++)MAIN[i]=0x801f;
    for(;;)blank();
}
extern "C" [[noreturn]] __attribute__((naked)) void returnMenu(campaign::MenuEntry){
    asm volatile("ldr sp, =0x023e0000\n b restoreLauncher");
}
#endif
