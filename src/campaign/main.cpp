#include "state.hpp"
#include "audio.hpp"
using Ink=uint16_t;
#include "../lcd.h"
#include "cartridge.hpp"
#include "hud.hpp"
#include "travel.hpp"
#include "sound.hpp"
#include "music_plan.hpp"
#include "feedback.hpp"
#include "console.hpp"
#include "translations.hpp"
#include "pause.hpp"
#include "bag.hpp"
#include "roads.hpp"
#ifndef FEZ_RETAIL
#include "rate.hpp"
#endif
#include "scope.hpp"
#include "restart.hpp"
#include "save_indicator.hpp"
inline void* operator new(size_t,void* p)noexcept{return p;}
namespace campaign {
using village::Fx;
using village::card::read;
using village::cartridge;
alignas(8) static uint8_t space[sizeof(Game)];
static Viewer viewer;
static Scope scope;
// The overlay clears BSS on every launch. Construct the journal here
// just as we do for Game, keeping its in-memory snapshot out of the ROM.
using SaveLog=Log<village::Eeprom>;
alignas(SaveLog) static uint8_t saveMemory[sizeof(SaveLog)];
alignas(4) static uint8_t page[512];
static unsigned pageAt;
static turns::Reader pages;
static bool readBank(unsigned pos,void* out,unsigned n){
    if(pos>cartridge[4].bytes||n>cartridge[4].bytes-pos)return false;
    pos+=cartridge[4].pos;
    auto d=(uint8_t*)out;
    while(n){
        unsigned head=pos&511,at=pos-head;
        if(!head&&!(uintptr_t(d)&3)&&n>=512){
            unsigned count=n&~511u;
            if(!village::card::bulkRead(at,d,count))return false;
            pos+=count;d+=count;n-=count;continue;
        }
        if(pageAt!=at){if(!read(at,page,512))return false;pageAt=at;}
        unsigned take=n<512-head?n:512-head;
        memcpy(d,page+head,take);pos+=take;d+=take;n-=take;
    }
    return true;
}
#ifdef FEZ_DSI
static bool stageCamera(unsigned pos,void* out,unsigned n){
    unsigned address;
    if(!pages.direct(pos,n,address,readBank))return false;
    return village::card::stageTurn(cartridge[4].pos+address,out,n);
}
#endif
bool fetch(unsigned pos,void* out,unsigned n){
    return pages.read(pos,out,n,readBank);
}
[[noreturn]] void fault(int id){
#ifdef FEZ_RETAIL
    // A failed read can precede both the font bank and the menu archive.
    // Keep "ОШИБКА ЧТЕНИЯ" available even if neither can be opened.
    static constexpr uint8_t message[][7]={
        {14,17,17,17,17,17,14},{21,21,21,21,21,21,31},{17,17,19,21,25,17,17},
        {31,16,16,30,17,17,30},{17,18,20,24,20,18,17},{14,17,17,31,17,17,17},
        {},{17,17,17,15,1,1,1},{31,4,4,4,4,4,4},{31,16,16,30,16,16,31},
        {17,17,17,31,17,17,17},{17,17,19,21,25,17,17},{15,17,17,15,5,9,17}
    };
    IO8(0x04000240)=0x81; // Bank A may still hold textures in first person.
    lcd(0x04000000);
    for(unsigned i=0;i<256*192;++i)MAIN[i]=0x8000;
    for(unsigned n=0;n<sizeof message/sizeof *message;++n)
        for(unsigned y=0;y<14;++y)for(unsigned x=0;x<10;++x)
            if(message[n][y/2]&(16>>(x/2)))MAIN[(89+y)*256+51+n*12+x]=0xffff;
#else
    IO16(0x0400006c)=0;
    for(int j=0;j<192;j++)for(int i=0;i<256;i++)
        MAIN[256*j+i]=(j>=88&&j<104&&i>=20&&i<20+id*13&&i%13<10)?0xffff:0x801f;
#endif
    while(true)blank();
}
static Input decode(int keys,int down){
    Input i{};
    i.move=((keys&16)!=0)-((keys&32)!=0);
    i.climb=((keys&64)!=0)-((keys&128)!=0);
    i.jump=down&1;i.jumpHeld=keys&1;i.drop=i.jump&&(keys&128);
    i.back=down&2;i.map=down&4;i.inventory=down&2048;
    i.turn=((down&256)!=0)-((down&512)!=0);
    i.interact=down&1024;i.interactHeld=keys&1024;
    i.code=down&1?64:down&256?32:down&512?16:down&16?8:down&32?4:down&128?2:down&64?1:0;
    return i;
}
}
extern "C" [[noreturn]] __attribute__((optimize("Os"))) void campaignMain(){
    using namespace campaign;
    IO8(0x04000240)=0x81;IO8(0x04000241)=0x89;IO8(0x04000242)=0x84;
    IO8(0x04000243)=0x80;
    if(!transfer().ceremony){
        lcd(0x04000000);
        IO16(0x0400006c)=0x8010;
    }
    lcd(0x04001000);
    Game& g=*new(space) Game;
    auto& saves=*new(saveMemory) SaveLog{};
    bank.level=bank.orientation=~0u;
#ifdef FEZ_DS_ORDER
    static_assert(sizeof viewer.depth==OrderWords*sizeof(uint16_t));
    projectionOrder=reinterpret_cast<uint16_t*>(viewer.depth);
#endif
    if(!pages.open(cartridge[4].bytes,readBank))fault(1);
    bank.hasTurns=true;
    bank.boot(g);
    if(!cards::begin(false)||!cards::story(g,nullptr))fault(6);
    Effects sound;
    sound.start();
    const bool ritual=transfer().ceremony;
    bool entry=!ritual&&!saves.resume(g);
    cards::SaveIndicator indicator{saves.notice};
    if(ritual)elderVisit(g,transfer());
    if(transfer().plus&&(entry||!saves.startPlus(g)))transfer().returnMenu(SaveFailure);
    if(entry){arrive(g,transfer());sound.play(Fx::Light);}
    TowerClock tower;
    tower.sync(g,IO32(0x023e4040));
    sound.bits=g.inventory.bits;sound.keys=g.inventory.keys;sound.anti=g.inventory.anti;
    // Texture bank D stays mapped until the first side view is displayed.
    // Sky and dashboard are never painted together. Reuse the RAM buffer
    // and invalidate the dashboard on exit before reading it again.
    Display hud{scope.skyFrame};
#ifndef FEZ_RETAIL
    village::Rate rate;
#endif
#if defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)
    auto onPower=[&](){
#ifndef FEZ_RETAIL
        rate.flush();
#endif
        if(!ritual&&!entry)saves.update(g,true);
        return !saves.warning;
    };
    dsiPower::track(onPower);
#endif
#ifdef FEZ_DSI
    unsigned prepareDelay=0;
#endif
    unsigned musicRoom=~0u,musicPlan=0;
    int last=4095;
    bool look=false,wake=false;
    village::Stylus stylus;
    bag::State previousBag{};
    bool bagVisible=false;
    static_assert(sizeof viewer.depth>=roads::Chart::space(roads::Limit)*sizeof(Pixel));
    auto paper=reinterpret_cast<Pixel*>(viewer.depth);
    roads::Chart chart{viewer.pixels,paper,g.story.nodes,g.story.nodeCount};
    bool onMap=false;
    bool changed=false;
    IntroPlayer film{viewer};
    IO16(0x0400010c)=0;IO16(0x0400010e)=0x83;
    int elapsed=556;unsigned stamp=0;
    for(;;){
        if(lidOpened()){
            WAKE9(4,0);
            stylus.cancel();wake=true;
            if(look){look=false;scope.stop();hud.cached=false;}
            last=village::controller();stamp=IO16(0x0400010c);elapsed=556;
#ifndef FEZ_RETAIL
            rate=village::Rate{};
#endif
        }
        unsigned now=IO16(0x0400010c);
        elapsed+=int((now-stamp)&65535);stamp=now;
        int limit=556*(g.act==Act::Warp?32:9);
        if(elapsed>limit)elapsed=limit;
        int keys=(~IO16(0x04000130)&1023)|((IO32(0x023e4000)&3)<<10);
        if(elapsed<556&&keys==last){blank();continue;}
        unsigned id=g.location;
        bool rotating=Viewer::fineTurn(g);
        tower.sync(g,IO32(0x023e4040));
        do{
            int down=keys&~last;last=keys;
            bool resumeTransition=false;
            if(wake){
                bool menu=!ritual&&g.act!=Act::Restart&&!g.ending.controls()&&
                          g.overlay==Overlay::None&&!g.scope.active()&&g.flow.screen!=Screen::Credits;
                if(!menu){
                    if(down&8)wake=false;
                    blank();stamp=IO16(0x0400010c);elapsed=556;break;
                }
                // A dark frame can otherwise stay on screen indefinitely
                // while the player has no indication that START is needed.
                resumeTransition=entry||g.phase!=Playing;
                wake=false;down=8;
            }
            Input input=entry?Input{}:decode(keys,down);
            stylus.read(input,g.overlay==Overlay::Map&&!g.speech()?TouchControls::Map:
                look||(!entry&&g.phase==Playing&&!g.cinematic()&&g.player.clip!=Die)?
                TouchControls::Look:TouchControls::Off,INPUT_IPC->touch,look,INPUT_IPC->anchor);
            if(g.flow.screen==Screen::Credits){
                if(down&1)saves.retry=0;
            }else if(look){
                if(down&(1024|1|2|4|8)){
                    look=false;scope.stop();hud.cached=false;elapsed=556;
                }else changed|=scope.steer(keys,input.lookX,input.lookY);
            }else if(resumeTransition||(!ritual&&!entry&&(down&8)&&g.phase==Playing&&g.act!=Act::Restart&&
                     !g.ending.controls()&&g.overlay==Overlay::None&&!g.scope.active())){
                stylus.cancel();using village::Pause;
                const bool ready=g.act==Act::Free&&!g.turning()&&!g.speech();
#ifndef FEZ_RETAIL
                rate.flush();
#endif
                reward::Spark::clear();
                auto previous=cards::active.lang;
                Pause menu(false,false,ready&&hasGlasses(g),ready&&g.fez&&g.dotDone);
                menu.resumeOnly=resumeTransition;
                auto result=menu.run(hud,sound,[&](){
                    saves.update(g,true);
                    return !saves.warning&&saves.generation;
                });
                if(!resumeTransition&&!cards::story(g,&previous))fault(6);
                hud.cached=false;last=village::controller();
#ifndef FEZ_RETAIL
                rate=village::Rate{};
#endif
                if(result==Pause::Title)transfer().returnMenu(BackToTitle);
                if(result==Pause::Menu||result==Pause::Slots)
                    transfer().returnMenu(result==Pause::Menu?PauseMenu:PickSlot);
                if(result==Pause::Bag){
                    Input input{};input.inventory=true;g.menuStep(input);
                    sound.play(Fx::MapOpen);
                }
                if(result==Pause::Look){
                    look=true;changed=true;
                    cards::top.hide();lowerScreen(hud,g,saves.warning);blank();copy(SUB,hud.p);
                    scope.begin(g,viewer);
                }
                elapsed=0;stamp=IO16(0x0400010c);break;
            }
            else{
#ifdef FEZ_DS_CLOUDS
                deferClouds=elapsed>=1112;
#endif
                if(g.speech()&&input.jump)input.back=true;
                auto prev=g.overlay;
                auto face=g.nav.face;auto version=g.nav.version;
                if(ritual&&(down&8)&&g.act!=Act::Restart){
                    g.enter(Act::Restart);
                }else{
                    g.dsMagnified=village::worldZoom()==village::LastZoom;
                    g.tick(input);
                }
                if(pendingIntro){
                    IntroPlayer reel{viewer};
                    reel.replay(sound,hud,pendingIntro==1);pendingIntro=0;
                    // The prologue transfers to a different renderer. Only
                    // the owner of the playable room may run the zoom.
                    if(ritual)transfer().returnMenu(FirstHome);
                    reel.approach(g,sound);
                    last=village::controller();stamp=IO16(0x0400010c);elapsed=0;
                    break;
                }
                if(prev!=g.overlay)sound.play(g.overlay==Overlay::None?Fx::MapClose:
                    g.overlay==Overlay::Treasure?Fx::MapZoomIn:Fx::MapOpen);
                else if(g.overlay!=Overlay::None){
                    if(face!=g.nav.face)sound.play(Fx::TileTurn);
                    else if(version!=g.nav.version)sound.play(Fx::CursorUp);
                }
                if(g.sight.active&&!hasGlasses(g))g.sight={};
                if(g.sight.active){
                    g.sight={};
                    look=true;changed=true;
                    cards::top.hide();lowerScreen(hud,g,saves.warning);blank();copy(SUB,hud.p);
                    scope.begin(g,viewer);
                    elapsed=556;stamp=IO16(0x0400010c);
                }
                if(entry&&g.unlocked(1)){entry=false;g.beginDoor(1);}
                sound.sample(g);
            }
            elapsed-=556;
            if(g.location!=id)break;
            // Do not skip a newly reached side while repaying work done
            // by the renderer. The remaining ticks stay on the clock.
            if(Viewer::fineTurn(g)){
                rotating=true;
                if(elapsed>=556&&unsigned(Viewer::cameraIndex(g))!=bank.orientation)break;
            }else if(rotating)break;
        }while(elapsed>=556);
        if(musicRoom!=g.location){
            musicRoom=g.location;
            musicPlan=roomPlan(g,g.location)-1;
        }
        auto& music=sound.music;
        auto& end=g.ending;
        unsigned level=g.overlay!=Overlay::None?40:g.cinematic()?60:98;
        if(g.heart.phase==Game::Heart::Shine)level=unsigned(level*bounded(1-g.heart.time/4));
        if(g.puzzle.fork>=0)level=unsigned(level*bounded(g.puzzle.music));
        if(end.stage==Finale::LastVillage&&!end.full&&end.film>=Finale::GridWait&&end.film<=Finale::DrumZoom)
            music.scene(2*LocationCount,12,0,98);
        else if(end.stage==Finale::LastVillage&&end.film==Finale::Solo&&music.dir)
            music.stream(music.dir->solo,98);
        else if(g.location==Elders||g.act==Act::Restart||g.act==Act::Shatter||end.rebuild()||
            (end.stage==Finale::LastVillage&&end.film!=Finale::ZoomOut&&end.film!=Finale::Wait&&end.film!=Finale::Pixelizer))
            music.stream(0,0);
        else{
            if(end.stage==Finale::LastVillage&&end.film==Finale::ZoomOut)level=unsigned(level*(1-.9f*bounded(end.time/33)));
            music.scene(musicPlan,unsigned(g.sun.hour),int(g.player.pos.y+.46875f),level,transitionPlan(g));
        }
        if(look){
#ifdef FEZ_RETAIL
            if(changed){scope.render(g,viewer);changed=false;}else blank();
#else
            bool rendered=changed;
#ifdef FEZ_DSI
            rate.context(g.location,g.room().side,PerfLook,false,rendered);
            rate.drawing(rendered,false);
#endif
            if(changed){scope.render(g,viewer,rate);changed=false;}else blank();
#ifdef FEZ_DSI
            rate.viewpoint(scope.eye,scope.heading(),scope.elevation());
#endif
            rate.present(rendered,rendered);
#endif
            continue;
        }
        if(!ritual&&!entry)saves.update(g);
        if(g.flow.screen==Screen::Credits&&!saves.warning&&saves.generation&&
           (saves.last.history.global&WorldHistory::CanPlus))transfer().returnMenu(EndCredits);
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
        rate.world(g.location,g.room().side,g.overlay==Overlay::Map?PerfMap:
                     g.overlay!=Overlay::None?PerfBag:g.cinematic()?PerfStory:PerfPlay,
                     g.player.speed!=0,g.turning());
        const auto& p=g.player;
        rate.drawing(g.phase==Playing&&g.act==Act::Free&&g.flow.screen==Screen::Play&&
                     !g.ending.controls()&&!g.turning()&&!g.viewTurn&&!g.machines.turn&&
                     !g.scope.active()&&!g.sight.active&&p.hanging<0&&p.climbing<0&&
                     (!p.grounded||p.speed!=0),!p.grounded);
#endif
        unsigned old=bank.orientation;
        if(g.act==Act::Restart){
            IntroPlayer{viewer}.boot(g.actTime);
            for(unsigned j=0;j<49152;j++)hud.p[j]=0x8000;
            hud.cached=false;hud.updated=true;
        }else if(end.stage==Finale::LastVillage&&((end.film>=Finale::GridWait&&end.film<=Finale::CubeZoom)||end.film>=Finale::Space)){
            film.movie(end);lowerScreen(hud,g,false);
        }else if(end.stage==Finale::LastVillage&&end.film==Finale::Splash){
            unsigned frame=unsigned(20+end.time*15);
            IntroPlayer{viewer}.image(opening::Title+(frame>100?100:frame));
            lowerScreen(hud,g,false);
        }else if(g.overlay==Overlay::Inventory||g.overlay==Overlay::Treasure){
            onMap=false;
            const auto& inv=g.inventory;
            const auto& nav=g.nav;
            unsigned face=nav.face&3;
            bag::State state{{g.awardedGold(),inv.maps,inv.artifacts,inv.anti},
                face,nav.selection[face],inv.keys,inv.bits,inv.hearts,inv.mapOrder,inv.artifactOrder};
            state.inspect=g.overlay==Overlay::Treasure;
            state.book=nav.bookOpen;
            state.angle=nav.angle;state.flip=nav.flip;
            state.side=g.mapSide;state.leaf=nav.leaf;
            if(face==2&&state.selected()){
                auto angle=[](float v){int a=int(roundf(v*1.9098593f))%12;return a<0?a+12:a;};
                state.frame=34+144*state.item()+12*angle(nav.tiltObject)+angle(nav.yawObject+nav.flip*3.14159265f);
            }
            // The archive holds 8 KiB per preview. Once the cube has
            // settled, leave the displayed page alone until the next input.
            if(bagVisible&&previousBag.face==state.face&&previousBag.spot==state.spot&&
               previousBag.angle==state.angle&&previousBag.flip==state.flip&&
               previousBag.book==state.book&&previousBag.leaf==state.leaf&&
               previousBag.inspect==state.inspect&&previousBag.frame==state.frame&&
               previousBag.side==state.side){
                blank();
#ifndef FEZ_RETAIL
                rate.present(false,false);
#endif
                continue;
            }
            previousBag=state;bagVisible=true;
            bag::Cube cube{viewer.pixels,viewer.sprite,reinterpret_cast<Pixel*>(viewer.depth)};
            cube.paint(state,[](unsigned id,Pixel* pixels){
                if(id>=610||!fetch(bank.catalog().treasures+8192*id,pixels,8192))fault(12);
            });
            lowerScreen(hud,g,saves.warning);
            viewer.gemFrame=~0u;viewer.celId=0;
        }else{
            film.current=~0u;bagVisible=false;
            if(g.overlay==Overlay::Map){
                if(!onMap){
                    chart.count=g.story.nodeCount;
                    if(!chart.begin(false))fault(6);
                    chart.progress(g);onMap=true;
                }
                chart.draw(g.nav,g.cursor);
            }else{onMap=false;viewer.paint(g,scope.skyFrame);}
#ifdef FEZ_DS_ISLANDS
            if(g.faraway.active()){hud.cached=false;hud.updated=false;}
            else
#endif
            lowerScreen(hud,g,saves.warning);
        }
        unsigned next=(IO16(0x0400000e)&0x800)?0:1;
        // A complete hidden page can be shown during this VBlank.
        // Leave the full interval for DMA when the dashboard changed.
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
        rate.swapping();
#endif
        scope.present(viewer.pixels,next,!hud.updated,g);
        // A lid close may have interrupted this swap. Drop the stale
        // frame and consume the opening before HUD, audio or prefetch.
        if(INPUT_IPC->opened!=INPUT_IPC->resumed){WAKE_PATH(22);continue;}
        IO16(0x0400000e)=0x4084|(next<<11);
        int scale=worldStep(g);
        IO32(0x04000030)=scale;IO32(0x04000034)=scale<<16;
        IO32(0x04000038)=128*(256-scale);IO32(0x0400003c)=96*(256-scale);
        if(hud.updated)copy(SUB,hud.p);
        reward::Spark::show();
        upperScreen(g,viewer);
        indicator.show(saves.notice,g.overlay==Overlay::None&&g.phase==Playing&&
                       !g.cinematic()&&!g.ending.controls());
#ifndef FEZ_RETAIL
#ifdef FEZ_DSI
        rate.angle(bank.orientation);
#endif
        rate.present(hud.updated);
#endif
#if defined(FEZ_WAKE_DIAG) && !defined(FEZ_RETAIL)
        if(WAKE_TRACE->arm9==12)WAKE_TRACE->arm9=13;
#endif
#ifdef FEZ_DSI
        // Keep optional SD traffic out of movement, turns and movies.
        // An opportunistic read may use the remaining interval only.
        if(TURN_REQUEST->state==TurnFailed){
            TURN_REQUEST->state=TurnIdle;
            prepareDelay=90;
        }
        if(prepareDelay)--prepareDelay;
        else if(!rotating&&id==g.location&&g.phase==Playing&&g.act==Act::Free&&
           g.overlay==Overlay::None&&!g.cinematic()&&!g.ending.controls()&&
           !g.scope.active()&&!g.sight.active&&!g.turning()&&!g.viewTurn&&
           !g.machines.turn&&g.player.grounded&&g.player.speed==0&&
           (keys&0x3f0)==0&&((IO16(0x0400010c)-stamp)&65535)<3*556){
            unsigned since=IO16(0x0400010c);
            auto spent=[&](){return ((IO16(0x0400010c)-since)&65535)>=160;};
            // Consume a completed read and start its successor without
            // ever spinning on the SD service. Keep the CPU slice short.
            if(Viewer::prepareTurn(g.camera,stageCamera,spent)&&
               TURN_REQUEST->state==TurnIdle&&!spent())
                Viewer::prepareTurn(g.camera,stageCamera,spent);
        }
#endif
        int dim=int(16*bounded(fmaxf(fmaxf(g.warp.black,g.pipe.black),fmaxf(g.fade,g.deathFade()))));
        float flash=g.flash();
        if(g.act==Act::Matrix)flash*=.6f;
        int white=int(16*bounded(fmaxf(flash,fmaxf(g.warp.white,g.puzzle.flash/.4f)))+.5f);
        IO16(0x0400006c)=dim?0x8000|dim:white?0x4000|white:0;
        if(id!=g.location||(old!=bank.orientation&&!Viewer::fineTurn(g))){stamp=IO16(0x0400010c);elapsed=0;}
    }
}
