#pragma once
namespace village {
// Slots 4 and 5 belong to dialogue and scene effects. Keep the four
// general voices in age order, including on a sample cache hit. Otherwise
// the second sound of a contact can immediately stop the first one.
struct EffectVoices {
    enum : unsigned {
        LastShared=unsigned(Fx::Count)-1,
#ifdef FEZ_FULL
#define STEP(name,path,gain,ms) name,
#include "step_samples.inc"
#undef STEP
#endif
        Samples
    };
    unsigned char age[4]={0,1,2,3};
    int take(int sample,const int* loaded){
        int index=0;
        for(int i=0;i<4;i++)if(loaded[age[i]]==sample){index=i;break;}
        int voice=age[index];
        for(;index<3;index++)age[index]=age[index+1];
        age[3]=voice;
        return voice;
    }
#ifdef FEZ_FULL
    // The logical cues keep their 3DS IDs. The original game chooses
    // any of the six recordings in that material's directory per contact.
    unsigned variation=0xb75e1043;
    unsigned sample(Fx fx){
        unsigned n=unsigned(fx),row;
        if(fx>=Fx::Grass1&&fx<=Fx::Stone2)row=(n-unsigned(Fx::Grass1))/2;
        else if(fx>=Fx::Grass3&&fx<=Fx::Stone3)row=n-unsigned(Fx::Grass3);
        else if(fx>=Fx::Metal1&&fx<=Fx::Metal6)row=3;
        else return n;
        // The shared Grass3 cue is step04 in the source files.
        static_assert(Samples<=256);
        static constexpr unsigned char clips[][6]={
            {unsigned(Fx::Grass1),unsigned(Fx::Grass2),GrassStep03,unsigned(Fx::Grass3),GrassStep05,GrassStep06},
            {unsigned(Fx::Wood1),unsigned(Fx::Wood2),unsigned(Fx::Wood3),WoodStep04,WoodStep05,WoodStep06},
            {unsigned(Fx::Stone1),unsigned(Fx::Stone2),unsigned(Fx::Stone3),StoneStep04,StoneStep05,StoneStep06},
            {unsigned(Fx::Metal1),unsigned(Fx::Metal2),unsigned(Fx::Metal3),unsigned(Fx::Metal4),unsigned(Fx::Metal5),unsigned(Fx::Metal6)}
        };
        variation=variation*1664525u+1013904223u;
        return clips[row][((variation>>16)*6)>>16];
    }
    unsigned random=0x613aec59;
    // The two layers of PlaySurfaceHit vary independently. Keep this
    // stream separate from gameplay RNG. A higher pitch shortens the timer.
    void contact(Fx fx,unsigned& gain,unsigned& scale){
        if(!((fx>=Fx::Grass1&&fx<=Fx::Stone2)||(fx>=Fx::WalkLeft&&fx<=Fx::Metal6)))return;
        random=random*1664525u+1013904223u;
        // Sixteen timer ratios, 2^(-pitch) in Q16 for +/- 0.1 octave.
        static constexpr short shift[]={4704,4058,3417,2783,2155,1532,915,304,-302,-902,-1497,-2086,-2670,-3248,-3821,-4389};
        scale=65536+shift[random>>28];
        if(!gain)gain=1; // The lowest audible setting can round Grass3 down to zero.
        gain=(gain*(230+(((random>>16)&255)*27>>8))+128)>>8;
    }
#endif
};
}
