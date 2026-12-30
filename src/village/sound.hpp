#pragma once
#include "cartridge.hpp"
#ifdef FEZ_FULL
#include "music.hpp"
#endif
namespace village {
enum class Fx {
#define FX(name,gain,ms) name,
#include "effects.inc"
#ifdef FEZ_FULL
#include "../campaign/effects.inc"
#endif
#undef FX
    Count
};
}
#include "effect_voices.hpp"
namespace village {
struct Sound {
#ifdef FEZ_FULL
    Music music;
#endif
    struct Entry { unsigned pos,words;uint16_t period,gain; };
    static constexpr unsigned Directory=(EffectVoices::Samples*sizeof(Entry)+511)&~511u;
    alignas(4) Entry clips[(Directory+sizeof(Entry)-1)/sizeof(Entry)];
    int loaded[6];
    EffectVoices voices;
    bool enabled=false;
    void start(){
        for(auto& c:loaded)c=-1;
        enabled=card::read(cartridge[2].pos,clips,Directory)&&clips[0].pos==Directory;
#ifdef FEZ_FULL
        if(enabled)music.start();
#endif
    }
    static void send(unsigned i,unsigned period,unsigned cmd){
        auto ipc=reinterpret_cast<volatile unsigned*>(0x023e4000);
        ipc[8+i]=period;
        ipc[1+i]=cmd;
        for(unsigned j=0;j<30000&&ipc[1+i];j++){}
    }
    void stop(int channel){send(channel,0,1);}
    void play(Fx effect,int channel=-1,int pan=64,unsigned volume=128,unsigned periodScale=65536){
        if(!enabled)return;
        unsigned n=unsigned(effect);
        if(n>=unsigned(Fx::Count))return;
#ifdef FEZ_FULL
        n=voices.sample(effect);
#endif
        auto& e=clips[n];
        if(e.words>3840||!e.words||e.pos+4*e.words>cartridge[2].bytes)return;
#ifdef FEZ_FULL
        volume=volume*volumeLevel()/10;
        if(!volume)return;
#endif
        int i=channel<0?voices.take(int(n),loaded):channel;
        stop(i);
        if(loaded[i]!=int(n)){
            auto data=reinterpret_cast<void*>(0x023e5000+i*15360);
            if(!card::read(cartridge[2].pos+e.pos,data,e.words*4)){enabled=false;return;}
            loaded[i]=n;
        }
        // The sample timer is a period. A lower pitch needs a larger
        // divisor. The default scale keeps the original timer exactly.
        unsigned gain=unsigned(e.gain)*volume/128;
#ifdef FEZ_FULL
        voices.contact(effect,gain,periodScale);
#endif
        unsigned period=(unsigned(e.period)*periodScale+32768)>>16;
        send(i,period,e.words|(gain<<16)|(unsigned(pan)<<24));
    }
};
}

#ifdef FEZ_FULL
#include "footsteps.hpp"
#endif
namespace village {
struct Foley : Sound {
    int talk=-1,page=-1,turn=0,climb=-1,hang=-1,zoom=0;
    Clip clip=Wakeup;
    unsigned frame=0,contacts=0,falls=0;
    float poseTime=0;
    uint8_t gripSurface=0;
    bool leftStep=false;
    bool feet=true,map=false,look=false,wasVine=false,broken=false;
    unsigned bits=0,chest=0,anti=0,solved=0,segment=0,part=0,age=0,gateAge=0,level=House;
    Travel::SceneStep scene=Travel::Free;
    void surfaceHit(unsigned surface){
#ifdef FEZ_FULL
        play(surfaceCue(surface,contacts));
#else
        // The small stand-alone village predates the campaign bank.
        surface&=63;
        auto material=surface==3?Fx::Wood1:surface?Fx::Stone1:Fx::Grass1;
        play(Fx(unsigned(material)+(contacts++&1)));
#endif
    }
#if defined(FEZ_LAUNCHER) && defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os"),target("thumb")))
#endif
    void follow(const Travel& g,int pressed,bool silent=false){
        auto& p=g.player;auto here=g.room().info.location;
        bool changed=level!=here;
        int speaking=g.approaching?-1:g.speaker;
        if(!silent){
            if(scene!=g.scene){
                if(g.scene==Travel::Spiral)play(Fx::DotHello);
                if(g.scene==Travel::Return||(g.scene==Travel::Free&&scene==Travel::Talk))play(Fx::DotHide);
                if(g.scene==Travel::Reading)play(Fx::TurnAway);
                if(scene==Travel::Reading)play(Fx::TurnBack);
                if(g.scene==Travel::Gift)play(Fx::Award);
                if(scene==Travel::Delivery)play(Fx::Exit);
                if(scene==Travel::Spiral||scene==Travel::Pan)stop(5);
            }
            if(g.scene==Travel::Delivery){
                if(g.segment!=segment&&segment&&segment<16){
                    auto hit=g.pack.script.path[segment].sound;
                    if(hit)play(hit==1?Fx::TubeHit:Fx::FloorHit);
                }
                if(age*Tick<g.pack.script.insertAt&&g.age*Tick>=g.pack.script.insertAt)play(Fx::TubeInsert);
            }
            if(g.scene==Travel::Reading&&g.age<=g.revealTime()&&g.age/4!=age/4){
                unsigned j=g.age/4;
                auto letter=g.letterText();
                if(letter[j]>32)play(Fx::Letter,4);
            }
            if((g.scene==Travel::Spiral||g.scene==Travel::Pan)&&g.age%99==1)play(Fx::DotMove,5);
            if(scene!=g.scene||part!=g.scriptPage){
                if(g.scene==Travel::Talk)play(g.tower()&&!g.scriptPage?Fx::DotHey:Fx::DotVoice,4);
                if(g.scene==Travel::Meeting)play(Fx::TalkGeezer,4);
                if(scene==Travel::Talk||scene==Travel::Meeting)play(Fx::Next);
            }
            if(speaking!=talk||g.page!=page){
                if(speaking>=0){
                    unsigned v=g.actor(g.speaker).voice;
                    play(Fx(unsigned(Fx::TalkGeezer)+(v>=6&&v<=12?v-6:0)),4);
                    play(talk<0?Fx::ScrollOpen:Fx::Next);
                }else if(talk>=0){stop(4);play(Fx::ScrollClose);}
            }
            if(g.look.active!=look)play(g.look.active?Fx::MapZoomIn:Fx::MapZoomOut);
            if(g.readMap!=map)play(g.readMap?Fx::MapOpen:Fx::MapClose);
            if(!changed&&g.zoom!=zoom)play(Fx::TileTurn);
            if(g.gateAge!=gateAge&&g.gateAge==3)play(Fx::Light);
            if(g.gateAge!=gateAge&&g.gateAge==31)play(Fx::Open);
            if((pressed&Up)&&g.scene==Travel::Free&&g.locked(g.entrance()))play(Fx::Denied);
            if(g.direction!=turn){
                if(g.direction==2)play(Fx::RotateCenter);
                else if(g.direction)play(g.direction<0?Fx::RotateLeft:Fx::RotateRight);
            }
            if(!changed&&g.bits()!=bits)play(Fx::BitChime);
            if(g.assembling&&clip!=Victory)play(Fx::Cube);
            if(g.chests!=chest)play(Fx::Chest);
            if(g.toast==105)play(Fx::Key);
            if(g.anti!=anti)play(Fx::Cube);
            if(g.solved!=solved)play(Fx::Secret);
            if(g.scene==Travel::Free&&!g.look.active&&!g.readMap){
                if(clip!=p.clip||changed){
                    switch(p.clip){
                    case Yawn:play(Fx::Yawn);break;
                    case CarryJump:case Jump:if(p.vertical>0||p.windup>0)play(Fx::Jump);break;
                    case EnterDoor:play(Fx::Enter);break;
                    case UnlockDoor:play(Fx::TurnAway);break;
                    case ExitDoor:play(changed?Fx::Exit:Fx::Respawn);break;
                    case Hoist:case PullFront:play(Fx::Hoist);break;
                    case PullCorner:play(Fx::ClimbCorner);break;
                    case Lower:case LowerCorner:play(Fx::LowerLedge);break;
                    case FrontToCorner:case BackToCorner:case CornerToBack:play(Fx::LedgeCorner);break;
                    case OverLadder:play(Fx::ClimbOverLadder);break;
                    case AirPanic:play(Fx::Air);break;
                    case RunTurn:play(Fx::TurnAround);break;
                    case LookUp:play(Fx::LookUp);break;
                    case LookDown:play(Fx::LookDown);break;
                    case Grab:play(Fx::GrabPickup);break;
                    case Lift:play(Fx::LiftLightPickup);break;
                    case DropTrile:play(Fx::DropLightPickup);break;
                    case Throw:play(Fx::ThrowLightPickup);break;
                    default:break;
                    }
                }
                if(p.clip==UnlockDoor&&p.frameIndex==7&&frame!=7)
                    play(g.world.doors[g.destination].key()?Fx::Unlock:Fx::OpenDoor);
                if(g.vase.broken&&!broken)play(Fx::VaseBreak);
                if(!changed&&!g.direction&&!turn&&falls==g.falls&&!g.door()){
                    // Sound follows the foot touching the surface, even
                    // across an animation wrap or a skipped contact cel.
                    auto contact=[&](unsigned at){
                        unsigned now=p.frameIndex;
                        if(clip!=p.clip)return now==at;
                        return frame<=now?frame<at&&at<=now:frame<at||at<=now;
                    };
                    bool pulled=clip==Hoist||clip==PullFront||clip==PullCorner||clip==OverLadder;
                    if(p.clip==Die&&clip!=Die)play(Fx::HardLand);
                    else if(!feet&&p.grounded&&p.climbing<0&&!pulled&&climb<0){
                        play(Fx::Land);
                        surfaceHit(p.surface);
                    }
                    if(p.pulling()){
                        if(p.clip==PullCorner&&contact(5))surfaceHit(gripSurface);
                        float at=p.clip==PullCorner?.58f:.5f;
                        if(p.clip==OverLadder?contact(5):p.timer>=at&&(clip!=p.clip||poseTime<at))
                            play(Fx::LedgeLand);
                    }
                    if(p.grounded&&((p.clip==Walk&&(contact(1)||contact(4)))||
                       (p.clip==Run&&(contact(0)||contact(3)))||
                       (p.clip==CarryWalk&&(contact(3)||contact(7)))||
                       (p.clip==CarryHeavyWalk&&(contact(0)||contact(4))))){
#ifdef FEZ_FULL
                        play(leftStep?Fx::WalkLeft:Fx::WalkRight);
                        leftStep=!leftStep;
#endif
                        surfaceHit(p.surface);
                    }
                }
                if(p.climbing>=0){
                    bool vine=g.room().climbs[p.climbing].vine();
                    wasVine=vine;
                    if(climb<0)play(vine?Fx::GrabVine:Fx::GrabLadder);
                    if((g.last&(Up|Down|Left|Right))&&g.clock%18==0)play(vine?Fx::Vine:Fx::Ladder);
                }else if(climb>=0&&!changed&&!p.grounded&&!p.pulling()&&p.clip!=OverLadder)
                    play(wasVine?Fx::DropVine:Fx::DropLadder);
                if((p.clip==ShimmyFront||p.clip==ShimmyBack)&&g.clock%15==0)play(Fx::Shimmy);
                if(hang<0&&p.hanging>=0)play(Fx::Grab);
                if(hang>=0&&p.hanging<0&&!p.grounded&&!p.pulling())play(Fx::Drop);
                switch(g.wildlife){
                case residents::Fx::Burrow:play(Fx::Burrow,5);break;
                case residents::Fx::Bird:play(Fx::Bird,5);break;
                case residents::Fx::BirdTakeOff:play(Fx::BirdTakeOff,5);break;
                case residents::Fx::BirdFly:play(Fx::BirdFly,5);break;
                case residents::Fx::CritterHide:play(Fx::CritterHide,5);break;
                case residents::Fx::CritterComeOut:play(Fx::CritterComeOut,5);break;
                default:break;
                }
                if(g.outside&&g.clock%643==113)play(Fx::Chirp,5,39);
                if(g.outside&&g.clock%1231==423&&p.pos.y>=42)play(Fx::Gull,5,86);
            }
        }
        if(!p.grounded||(p.clip!=Walk&&p.clip!=Run&&p.clip!=CarryWalk&&p.clip!=CarryHeavyWalk))
            leftStep=false;
        if(unsigned(p.hanging)<g.room().info.platforms)
            gripSurface=g.room().platforms[p.hanging].surface;
        falls=g.falls;poseTime=p.timer;
        broken=g.vase.broken;frame=p.frameIndex;
        level=here;talk=speaking;page=g.page;turn=g.direction;climb=p.climbing;hang=p.hanging;
        zoom=g.zoom;clip=p.clip;feet=p.grounded;map=g.readMap;look=g.look.active;
        bits=g.bits();chest=g.chests;anti=g.anti;solved=g.solved;segment=g.segment;gateAge=g.gateAge;
        part=g.scriptPage;scene=g.scene;age=g.age;
    }
};
}
