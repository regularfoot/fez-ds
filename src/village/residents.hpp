#pragma once
#include "layout.hpp"
#include "audio.hpp"

// Reuse the game's patrol, turn, flight and proximity logic without
// instantiating the 3DS Game object or loading unrelated rooms.
namespace village::residents {
using Fx=fez::audio::Sound;
using Patrol=fez::Game::Patrol;
struct Game {
    const Room& level;
    const Player& player;
    Vec3 camera;
    Patrol* patrols;
    int speaker,page;
    unsigned transitions;
    Fx& cue;
    struct { unsigned created; } history{0x3fd51d17};
    unsigned location=level.info.location;
    bool pendingSpeech=false;
    float speakerTarget=0;
    const Room& room()const{return level;}
    float zoom()const{return level.zoom();}
    void playAt(Fx id,Vec3){cue=id;}
    inline void resetNpcs();
    inline void updateNpcs(float);
};
#include "npc.inc"
}
