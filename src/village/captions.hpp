#pragma once
#include "cards.hpp"
namespace cards {
// Scene and NPC page numbers in the village journal belong to the
// primary script. Use those indices to drive the camera and save file,
// and map only the visible page and its A-button delay.
struct Captions {
    alignas(4) Cues local;
    uint16_t at[Limit+1];
    char16_t letter[160];
    unsigned part=0;

    unsigned page(unsigned source)const{return at[source]+part;}
    template<class P> bool advance(P& index,unsigned count,unsigned source){
        if(page(source)+1<at[source+1]){++part;return true;}
        part=0;
        while(unsigned(index)+1<count){
            ++index;
            if(at[source+1]!=at[source])return true;
            ++source;
        }
        return false;
    }
};
inline Captions captions;
}
