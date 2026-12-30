#pragma once
// Share the actual cartridge effect order, using a test hook in place of
// ARM7 writes. The dispatcher filters and pans commands before this call.
namespace village {
enum class Fx {
#define FX(name,gain,ms) name,
#include "../src/village/effects.inc"
#include "../src/campaign/effects.inc"
#undef FX
    Count
};
constexpr S sources[]={
#define FX(name,gain,ms) S::name,
#include "../src/village/effects.inc"
#include "../src/campaign/effects.inc"
#undef FX
};
struct Sound {
    void play(Fx id,int channel=-1,int pan=64,unsigned volume=128,unsigned periodScale=65536){
        assert(channel>=-1&&channel<6&&pan>=0&&pan<=127&&volume<=128);
        assert(periodScale>=16384&&periodScale<=262144);
        if(id==Fx::Count){++missing;return;}
        if(volume)received(sources[unsigned(id)],periodScale,pan,volume);
    }
};
}
#include "feedback.hpp"
