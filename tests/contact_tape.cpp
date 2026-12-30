#include "cartridge_fixture.hpp"
#include "state.hpp"
#include "audio.hpp"
#include "pad.hpp"
#include "input_tape.hpp"
#include <new>
#include <vector>
#include <cstring>

// The reference unit is compiled against the same cartridge room definitions.
// Only its event dispatch is needed. No audio sample or music is loaded.
#include "donor_listener.inc"
using namespace fez;
using S=audio::Sound;

static bool contact(S id){
    switch(id){
#define MOVEMENT(name) case S::name:return true;
        MOVEMENT(Jump)
        MOVEMENT(Air)
        MOVEMENT(HardLand)
        MOVEMENT(WalkLeft)
        MOVEMENT(WalkRight)
        MOVEMENT(Metal1)
        MOVEMENT(Metal2)
        MOVEMENT(Metal3)
        MOVEMENT(Metal4)
        MOVEMENT(Metal5)
        MOVEMENT(Metal6)
        MOVEMENT(Grass1)
        MOVEMENT(Grass2)
        MOVEMENT(Grass3)
        MOVEMENT(Stone1)
        MOVEMENT(Stone2)
        MOVEMENT(Stone3)
        MOVEMENT(Wood1)
        MOVEMENT(Wood2)
        MOVEMENT(Wood3)
        MOVEMENT(Land)
        MOVEMENT(Grab)
        MOVEMENT(GrabVine)
        MOVEMENT(GrabLadder)
        MOVEMENT(Vine)
        MOVEMENT(Ladder)
        MOVEMENT(Drop)
        MOVEMENT(DropVine)
        MOVEMENT(DropLadder)
        MOVEMENT(ClimbOverLadder)
        MOVEMENT(ClimbCorner)
        MOVEMENT(Hoist)
        MOVEMENT(LowerLedge)
        MOVEMENT(LedgeCorner)
        MOVEMENT(LedgeLand)
        MOVEMENT(Shimmy)
        MOVEMENT(Splash)
        MOVEMENT(SwimStroke)
        MOVEMENT(Drown)
        MOVEMENT(Burn)
        MOVEMENT(OpenDoor)
        MOVEMENT(Unlock)
#undef MOVEMENT
        default:return false;
    }
}
const char* names[]={
#define SFX(id, name, length) #id,
#define BGM(id, name, length) #id,
#include "sounds.inc"
#undef SFX
#undef BGM
};
static std::vector<S> actual,expected;
static unsigned unmapped[audio::Total];
static unsigned missing=0;
static bool environment(S s){
    return (s>=S::Crystal1&&s<=S::Crystal17)||s==S::Caterpillar||s==S::Tit||s==S::Toad||s==S::Crow;
}
struct ObservedCue { S id;unsigned period;int pan;unsigned gain; };
static std::vector<ObservedCue> sounds;
static void received(S s,unsigned period,int pan,unsigned volume){
    if(contact(s))actual.push_back(s);
    if(environment(s))sounds.push_back({s,period,pan,volume});
}
#include "effects_fixture.hpp"
using namespace campaign;
int main(int argc,char** argv){
    if((argc!=3&&argc!=4)||!openCart(argv[1]))return 2;
    alignas(Game) static unsigned char backing[sizeof(Game)];
    Game& g=*new(backing) Game;
    bank.boot(g);g.replayEpoch=604800;
    if(argc==4){
        Save seed{};
        FILE* f=fopen(argv[3],"rb");assert(f&&fread(&seed,1,sizeof seed,f)==sizeof seed);
        fclose(f);
        assert(seed.valid()&&seed.used()&&(seed.history.global&WorldHistory::Plus));
        g.replayEpoch=seed.history.created;
        seed.restore(g);
    }else{
        g.newGame();
        g.resume(true);
    }
    probe::InputTape tape{};
    assert(tape.open(argv[2]));
    static audio::Mixer mixer;
    // Do not mistake the zero-initialized song slot for a jump effect.
    for(auto& row:mixer.bank){
        for(auto& n:row.header.notes)n=unsigned(S::Count);
        row.header.chord=unsigned(S::Count);
    }
    audio::Listener ref;
    campaign::Effects ds;
    unsigned previous=0,errors=0,total=0,totalDS=0,seen[audio::Total]={};
    unsigned emitted=0,clipped=0,matched=0,pitched=0;
    for(unsigned t=0;t<tape.total;++t){
        auto step=tape[t];assert(!tape.failed);
        g.replayEpoch+=step.slept();
        g.tick(testpad::decode(step.buttons(),previous));
        previous=step.buttons();
        actual.clear();expected.clear();
        audio::Mix events{};
        ref.update(events,g,mixer,0,Tick);
        for(unsigned j=0;j<events.count;++j){
            auto id=events.events[j].sound;
            if(contact(id)){expected.push_back(id);++seen[unsigned(id)];}
            if(unsigned(id)<audio::Effects&&ds.effect(id)==village::Fx::Count)
                ++unmapped[unsigned(id)];
        }
        sounds.clear();
        ds.sample(g);
        unsigned at=0;
        for(unsigned j=0;j<events.count;++j){
            auto& e=events.events[j];
            if(!environment(e.sound))continue;
            if(e.level<=.015f){++clipped;continue;}
            if(at<sounds.size()){
                auto& dsCue=sounds[at];
                // The DS timer is the reciprocal of the source playback rate.
                float rate=exp2f(e.pitch/16384.f);
                if(e.pitch)++pitched;
                if(dsCue.id==e.sound&&fabsf(dsCue.period*rate-65536)<3&&
                   dsCue.pan==64+int(e.pan*63)&&dsCue.gain==unsigned(fminf(e.level,1.f)*128))++matched;
            }
            ++at;
        }
        emitted+=at;
        if(sounds.size()!=at)++errors;
        if(expected!=actual&&++errors<=12){
            printf("mismatch tick=%u room=%s ref",t,sceneFiles[g.location]);
            for(S s:expected)printf(" %s",names[unsigned(s)]);
            printf(" ds");
            for(S s:actual)printf(" %s",names[unsigned(s)]);
            puts("");
        }
        total+=expected.size();totalDS+=actual.size();
    }
    const unsigned ticks=tape.total;
    tape.close();
    for(unsigned k=0;k<audio::Effects;++k)if(seen[k])printf("checked %s %u\n",names[k],seen[k]);
    for(unsigned k=0;k<audio::Effects;++k)if(unmapped[k])printf("no-name-match %s %u\n",names[k],unmapped[k]);
    printf("environment cues=%u matched=%u below_threshold=%u pitched=%u\n",emitted,matched,clipped,pitched);
    printf("unmapped DS world cues %u\n",missing);
    printf("footsteps and contacts ticks=%u donor=%u ds=%u mismatched_ticks=%u\n",ticks,total,totalDS,errors);
    gomez.cels.data=nullptr;
    fclose(cart);
    return !total||errors||missing||matched!=emitted?1:0;
}

