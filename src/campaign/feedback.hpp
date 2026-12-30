#pragma once
#include "../village/footsteps.hpp"
// The same event dispatcher is used by the ARM build and the read-only
// contact probes. Only the six-channel output device differs in the test.
namespace campaign {
using village::Fx;
using village::Sound;
// Keep the event code compact on ARM9. Inlining the cartridge reader
// at individual sound triggers would exceed the DS overlay allocation.
#ifdef FEZ_FULL
#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
#endif
struct Effects : Sound {
    int talk=-1,turn=0;
    Clip clip=Idle;
    bool ground=false;
    unsigned bits=0,keys=0,anti=0,light=0,gates=0;
    unsigned sequence=0,mailSegment=0,revealed=0;
    bool inserted=false,reading=false,reboot=false;
    LesserWarp::Phase warp=LesserWarp::Down;
    Act act=Act::Free;
    static Fx effect(audio::Sound id){
        switch(id){
#define FX(name,gain,ms) case audio::Sound::name:return Fx::name;
#include "../village/effects.inc"
#include "effects.inc"
#undef FX
            default:return Fx::Count;
        }
    }
    // Sample on each simulation tick. Count foot contacts by animation
    // phase, including the wrap of the cycle and a descending ladder.
    unsigned location=LocationCount,falls=0,cel=0,contacts=0,gripSurface=0;
    int climbing=-1,hanging=-1;
    float lastY=0,poseTime=0,stroke=0;
    bool onVine=false,leftStep=false;
    Phase phase=Playing;
    void surfaceHit(unsigned surface){
        play(village::surfaceCue(surface,contacts));
    }
    void movement(const Game& g){
        const auto& p=g.player;
        bool same=location==unsigned(g.location);
        unsigned now=p.frameIndex;
        auto contact=[&](unsigned frame,bool reverse=false){
            if(clip!=p.clip)return now==frame;
            if(reverse)return cel>=now?now<=frame&&frame<cel:now<=frame||frame<cel;
            return cel<=now?cel<frame&&frame<=now:frame>cel||frame<=now;
        };
        auto reached=[&](float time){return p.timer>=time&&(clip!=p.clip||poseTime<time);};
        if(p.sinking&&clip!=Flail)play(g.room().info.liquid==Lava?Fx::Burn:Fx::Drown);
        if(p.swimming()&&clip!=Tread&&clip!=Swim)play(Fx::Splash);
        if(p.clip==Swim&&p.stroke>0&&(!same||p.stroke>stroke))play(Fx::SwimStroke);
        if(g.effect==Reward::OpeningDoor&&p.clip==UnlockDoor&&now>=7&&
           (clip!=UnlockDoor||cel<7)&&unsigned(g.portal)<g.room().info.portals)
            play(g.room().doors[g.portal].key()?Fx::Unlock:Fx::OpenDoor);
        if(location!=LocationCount&&phase!=g.phase){
            if(g.phase==Leaving)play(Fx::Enter);
            if(g.phase==Arriving&&g.act!=Act::Delivery)play(Fx::Exit);
        }
        if(same&&phase==Playing&&g.phase==Playing&&falls==g.falls&&
           !turn&&!g.turning()&&!g.cinematic()){
            if(p.vertical>0&&((p.clip==Jump&&(ground||clip!=Jump))||
               (ground&&(p.clip==CarryJump||p.clip==CarryHeavyJump))))play(Fx::Jump);
            if(p.clip==Jump&&clip!=Jump&&p.vertical<0){
                if(climbing>=0)play(onVine?Fx::DropVine:Fx::DropLadder);
                else if(hanging>=0)play(Fx::Drop);
            }
            bool pulled=clip==Hoist||clip==PullFront||clip==PullCorner||clip==OverLadder;
            if(p.clip==Die&&clip!=Die)play(Fx::HardLand);
            else if(!ground&&p.grounded&&p.climbing<0&&!pulled&&climbing<0){
                play(Fx::Land);
                surfaceHit(p.surface);
            }
            if(clip!=p.clip||cel!=now)switch(p.clip){
                case Idle:if(now==1||now==13)play(Fx::Blink);break;
                case Yawn:if(!now)play(Fx::Yawn);break;
                case IdleSleep:
                    if(now==1)play(Fx::Yawn);
                    if(now==51)play(Fx::Blink);
                    break;
                case LookUp:if(!now)play(Fx::LookUp);break;
                case LookDown:if(!now)play(Fx::LookDown);break;
                case LookLeft:if(!now)play(Fx::LookLeft);break;
                case LookRight:if(!now)play(Fx::LookRight);break;
                case RunTurn:if(!now)play(Fx::TurnAround);break;
                default:break;
            }
            if(p.pulling()){
                if(clip!=p.clip)play(p.clip==OverLadder?Fx::ClimbOverLadder:
                                    p.clip==PullCorner?Fx::ClimbCorner:Fx::Hoist);
                if(p.clip==PullCorner&&contact(5))surfaceHit(gripSurface);
                if(p.clip==OverLadder?contact(5):reached(p.clip==PullCorner?.58f:.5f))
                    play(Fx::LedgeLand);
            }
            if(p.clip==Lower||p.clip==LowerCorner){
                if(clip!=p.clip)play(Fx::LowerLedge);
                if(reached(p.clip==Lower?.3f:.58f*1.25f))play(Fx::Grab);
            }else if(p.clip==FrontToCorner||p.clip==BackToCorner||p.clip==CornerToBack){
                if(clip!=p.clip)play(Fx::LedgeCorner);
            }else if((p.clip==HangFront||p.clip==HangBack||p.clip==Corner)&&p.hanging>=0&&
                     reached(.1f)&&(clip==p.clip||hanging<0))play(Fx::Grab);
            if((p.clip==ShimmyBack||p.clip==ShimmyFront)&&contact(2))play(Fx::Shimmy);
            if(unsigned(p.climbing)<g.room().info.climbs){
                bool vine=g.room().climbs[p.climbing].vine();
                bool across=p.clip==AcrossFront||p.clip==AcrossBack;
                bool reverse=!vine&&p.pos.y<lastY;
                if(climbing<0)play(vine?Fx::GrabVine:Fx::GrabLadder);
                else if(across?contact(0):(contact(1,reverse)||contact(4,reverse)))
                    play(vine?Fx::Vine:Fx::Ladder);
            }
            if(p.grounded&&((p.clip==Walk&&(contact(1)||contact(4)))||
                (p.clip==Run&&(contact(0)||contact(3)))||
                (p.clip==CarryWalk&&(contact(3)||contact(7)))||
                (p.clip==CarryHeavyWalk&&(contact(0)||contact(4))))){
                play(leftStep?Fx::WalkLeft:Fx::WalkRight);
                leftStep=!leftStep;
                surfaceHit(p.surface);
            }
            if(p.clip==AirPanic&&clip!=AirPanic)play(Fx::Air);
        }
        if(!p.grounded||(p.clip!=Walk&&p.clip!=Run&&p.clip!=CarryWalk&&p.clip!=CarryHeavyWalk))
            leftStep=false;
        if(unsigned(p.hanging)<g.room().info.platforms)
            gripSurface=g.room().platforms[p.hanging].surface;
        onVine=unsigned(p.climbing)<g.room().info.climbs&&g.room().climbs[p.climbing].vine();
        location=g.location;falls=g.falls;phase=g.phase;cel=now;
        lastY=p.pos.y;poseTime=p.timer;stroke=p.stroke;climbing=p.climbing;hanging=p.hanging;
    }

    void sample(const Game& g){
        if(g.soundSequence-sequence>Game::CueCapacity)sequence=g.soundSequence-Game::CueCapacity;
        // A single physics tick can report several contacts of the
        // same type. The original listener plays the strongest one once.
        unsigned first=sequence;
        while(sequence!=g.soundSequence){
            unsigned at=sequence++;
            const auto* best=&g.sounds[at%Game::CueCapacity];
            bool earlier=false;
            for(unsigned j=first;j!=g.soundSequence;++j){
                const auto& cue=g.sounds[j%Game::CueCapacity];
                if(cue.id!=best->id)continue;
                if(j-first<at-first){earlier=true;break;}
                if(cue.gain>best->gain)best=&cue;
            }
            if(earlier||!(best->gain>.015f))continue;
            int pan=64+int(63*best->pan);
            unsigned vol=best->gain>=1?128:unsigned(best->gain*128);
            unsigned period=best->pitch?unsigned(65536*exp2f(-best->pitch/16384.f)+.5f):65536;
            play(effect(best->id),-1,pan,vol,period);
        }
        if(g.warp.phase!=warp){
            warp=g.warp.phase;
            if(warp==LesserWarp::Rising)play(Fx::LesserRise,5);
            if(warp==LesserWarp::Lowering)play(Fx::LesserLower,5);
            if(warp==LesserWarp::Accelerating)play(Fx::LesserActivate,5);
        }
        if(g.act==Act::Delivery||act==Act::Delivery){
            if(mailSegment&&mailSegment<16&&g.mailSegment!=mailSegment){
                unsigned hit=g.story.letterPath[mailSegment].sound;
                if(hit)play(hit==1?Fx::TubeHit:Fx::FloorHit);
            }
            if(!inserted&&g.mailAge>=g.insertAt){play(Fx::TubeInsert);inserted=true;}
            mailSegment=g.mailSegment;
        }else{mailSegment=0;inserted=false;}
        auto page=g.speech();
        bool letter=page&&page->group==Letter;
        if(letter!=reading){
            play(letter?Fx::TurnAway:Fx::TurnBack);
            reading=letter;revealed=0;
        }
        if(letter&&g.letter.visible()>revealed){
            unsigned next=g.letter.visible();
            if(next==revealed+1&&g.letterText[revealed]>32)play(Fx::Letter,4);
            revealed=next;
        }
        if(g.act!=act&&g.act==Act::Warp)play(Fx::Warp,5);
        if(g.act!=act&&g.act==Act::Rise)play(Fx::HexSlow,5);
        if(g.act!=act&&g.act==Act::Beam)play(Fx::Night,5);
        if(g.act!=act&&g.act==Act::Matrix)play(Fx::Matrix,5);
        if(g.act!=act&&g.act==Act::Disappear)play(Fx::HexDisappear,5);
        if(g.act!=act&&g.act==Act::BeamGrow)play(Fx::TinyBeam,5);
        if(g.act!=act&&g.act==Act::Burst)play(Fx::Rays,5);
        if(g.act!=act&&g.act==Act::FirstTurn)play(Fx::Award);
        if(g.act!=act&&g.act==Act::Shatter)play(Fx::Fault1,5);
        if(g.act==Act::Restart&&g.actTime>=3){
            if(!reboot)play(Fx::Reboot,5);
            reboot=true;
        }else reboot=false;
        if(g.act!=act&&g.act==Act::DotSpiral)play(Fx::DotHello);
        if(g.act!=act&&act==Act::DotTour)play(Fx::DotHide);
        act=g.act;
        auto& p=g.player;auto& bag=g.inventory;
        if(g.gateLights!=light)play(Fx::Light);
        if(g.gateFades!=gates)play(Fx::Open);
        if(g.page>=0&&talk!=g.page&&!letter)play(g.speaker<0?Fx::DotVoice:Fx::TalkBoy,4);
        if(talk>=0&&g.page!=talk&&!letter)play(Fx::Next);
        if(g.turnDir&&g.turnDir!=turn)play(g.turnDir==2?Fx::RotateCenter:g.turnDir>0?Fx::RotateRight:Fx::RotateLeft);
        movement(g);
        if(clip!=OpenChest&&p.clip==OpenChest)play(Fx::Chest);
        if(bits<bag.bits)play(bag.bits-bits==1?Fx::BitChime:Fx::Cube);
        if(g.assembling&&clip!=Victory)play(Fx::Cube);
        if(keys<bag.keys)play(Fx::Key);
        if(anti<bag.anti)play(Fx::Cube);
        clip=p.clip;ground=p.grounded;talk=g.page;turn=g.turnDir;light=g.gateLights;
        bits=bag.bits;keys=bag.keys;anti=bag.anti;gates=g.gateFades;
    }
};
#ifdef FEZ_FULL
#pragma GCC pop_options
#endif
}
