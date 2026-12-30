// Listen for the commands the DS campaign actually sends to its six
// hardware channels. No speaker, music or mixer output is synthesized.
#include "cartridge_fixture.hpp"
#include "audio.hpp"
#include "approach.hpp"
#include <new>
#include <vector>

using namespace fez;
using S=audio::Sound;
static unsigned heard[audio::Total],missing=0;
static unsigned lastImpact,verifiedImpacts;
static void received(S s,unsigned scale,int,unsigned){
    ++heard[unsigned(s)];
    if(s==S::FloorHit)lastImpact=scale;
}
#include "effects_fixture.hpp"
#define FEZ_FULL
#include "effect_voices.hpp"
#undef FEZ_FULL
namespace {
alignas(Game) unsigned char storage[sizeof(Game)];
Game& g=*new(storage) Game;
campaign::Effects listener;
unsigned failed=0,passed=0;
void listen(unsigned=1){listener.sample(g);}
unsigned count(S id){return heard[unsigned(id)];}
void begin(unsigned level){testpad::arrival(g,level,0);}
void check(bool ok,const char* name,int line,const char* condition){
    if(ok){++passed;return;}
    ++failed;
    printf("mismatch %s:%d %s\n",name,line,condition);
}
#define CHECK(x) check((x),__func__,__LINE__,#x)
#include "ds_checks.inc"

void materialRecordings(){
    using namespace village;
    EffectVoices q;
    unsigned seen[EffectVoices::Samples]{};
    for(unsigned material=0;material<4;++material){
        unsigned hits=0,distinct=0;
        for(unsigned n=0;n<128;++n){
            auto logical=surfaceCue(material|(n%4<<6),hits);
            unsigned sample=q.sample(logical);
            assert(sample<EffectVoices::Samples);
            if(!seen[sample]){++distinct;seen[sample]=material+1;}
            assert(seen[sample]==material+1);
        }
        assert(distinct==6);
    }
    for(unsigned i:{unsigned(Fx::Grass1),unsigned(Fx::Grass2),unsigned(Fx::Grass3),
                    unsigned(EffectVoices::GrassStep03),unsigned(EffectVoices::GrassStep05),unsigned(EffectVoices::GrassStep06)})assert(seen[i]==1);
    for(unsigned i=unsigned(Fx::Metal1);i<=unsigned(Fx::Metal6);++i)assert(seen[i]==2);
    for(unsigned i:{unsigned(Fx::Stone1),unsigned(Fx::Stone2),unsigned(Fx::Stone3),
                    unsigned(EffectVoices::StoneStep04),unsigned(EffectVoices::StoneStep05),unsigned(EffectVoices::StoneStep06)})assert(seen[i]==3);
    for(unsigned i:{unsigned(Fx::Wood1),unsigned(Fx::Wood2),unsigned(Fx::Wood3),
                    unsigned(EffectVoices::WoodStep04),unsigned(EffectVoices::WoodStep05),unsigned(EffectVoices::WoodStep06)})assert(seen[i]==4);
    for(unsigned i=0;i<unsigned(Fx::Count);++i)if(!seen[i])assert(q.sample(Fx(i))==i);
    puts("Six distinct samples per material, no crossovers, other effects unchanged");
}
void contactVoices(){
    using namespace village;
    EffectVoices q;
    int loaded[4]={-1,-1,-1,-1};
    unsigned hits=0,low=65536,high=65536;
    auto emit=[&](Fx fx){
        unsigned sample=q.sample(fx);
        int n=q.take(int(sample),loaded);
        assert(unsigned(n)<4);
        loaded[n]=int(sample);
        unsigned gain=100,scale=65536;
        q.contact(fx,gain,scale);
        assert(gain>=90&&gain<=100&&scale>=61147&&scale<=70240);
        if(scale<low)low=scale;
        if(scale>high)high=scale;
        return n;
    };
    for(unsigned material:{0u,1u,2u,3u}){
        // The third foot reuses the first cached sample. A simple round
        // robin on misses used to stop it on the following material cue.
        for(unsigned n=0;n<12;n++){
            int foot=emit(n&1?Fx::WalkLeft:Fx::WalkRight);
            int hit=emit(surfaceCue(material|(n%4<<6),hits));
            assert(foot!=hit);
        }
    }
    assert(low<65536&&high>65536);
    unsigned gain=88,scale=65536;
    q.contact(Fx::Land,gain,scale);
    assert(gain==88&&scale==65536);
    puts("48 paired steps in four materials, distinct voices, pitch, volume and landing OK");
}

void landing(){
    reset();
    auto& p=g.player;
    p.grounded=false;p.pose(Jump);p.vertical=-.2f/Tick;listen();
    CHECK(!count(S::Drop));
    p.grounded=true;p.vertical=0;p.surface=3;listen();
    CHECK(count(S::Land)==1&&count(S::Wood1)==1);
    p.pose(Walk);p.frameIndex=1;listen();
    CHECK(count(S::WalkRight)==1&&!count(S::WalkLeft));
}
}
int main(int argc,char** argv){
    using namespace campaign;
    if(argc!=2||!openCart(argv[1]))return 2;
    bank.boot(g);g.replayEpoch=604800;
    begin(World);
    assert(g.room().info.platforms&&g.room().info.portals&&!g.cinematic());
    for(unsigned i=1;i<=4;++i){
        unsigned x=failed,y=passed;
        contacts(i);
        printf("contacts %u ticks passed=%u failed=%u\n",i,passed-y,failed-x);
    }
    if(!g.room().info.climbs){
        assert(g.room().climbs.allocate(1));
        g.room().info.climbs=1;g.room().climbs[0]={};
    }
    materialRecordings();
    contactVoices();
    climbing();
    landing();
    pickups();
    assert(verifiedImpacts==2);
    puts("Timed box impacts: quiet at -1, lower pitch at -4 and -13, no repeat while resting");
    printf("DS events checks=%u failed=%u unmapped=%u\n",passed+failed,failed,missing);
    gomez.cels.data=nullptr;
    fclose(cart);
    return failed?1:0;
}

