#pragma once
// Both processors run with IRQs masked. Only ARM7 touches the power chip.
// The single producer waits for ARM9 to finish its last journal transaction.
enum { PowerReturn=1, PowerOff=2, PowerSafe=4 };
#include "../village/input_ipc.h"
#define POWER_STATE (INPUT_IPC->power)
static inline unsigned powerAction(unsigned events){
    if(events>=255)return 0;
    return (events&2)?(unsigned)PowerOff:(events&1);
}
#ifdef __cplusplus
#include "wake_trace.h"
namespace dsiPower {
inline void* context;
inline bool (*save)(void*);
inline bool warned;
template<class F> void track(F& action){
    warned=false;
    context=&action;
    save=[](void* p){return (*static_cast<F*>(p))();};
}
inline void clear(){save=nullptr;context=nullptr;warned=false;}
inline unsigned prepare(unsigned request){
    if(request!=PowerReturn&&request!=PowerOff)return 0;
    // Leave the in-game SD warning visible on the first failed short
    // press. The next press can leave using the preceding valid record.
    if(save&&!save(context)&&!warned&&request==PowerReturn){
        warned=true;
        return 0;
    }
    return request|PowerSafe;
}
__attribute__((noinline)) inline void respond(volatile unsigned& state){
    state=prepare(state);
    // ARM7 clears the handshake if a reset is unavailable.
    // A missed reply must not trap a lid poll, even if the LCD and
    // timers are stopped. prepare() already finished the journal.
    unsigned guard=160000000;
    while(state&PowerSafe){
        if(!--guard){state=0;WAKE9(0,96);return;}
    }
}
}
#endif
