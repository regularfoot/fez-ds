#pragma once
#include "input_ipc.h"
// Reuse the port's dead zone, drag accumulation and normalized C-stick
// axes. A new stroke must not inherit the previous contact's centre.
namespace village {
struct Stylus {
    fez::TouchControls controls{};
    unsigned stroke=0;
    static void track(unsigned anchor){
#if defined(FEZ_FULL) && defined(__arm__)
        INPUT_IPC->panAnchor=anchor;
#else
        (void)anchor;
#endif
    }
    void read(fez::Input& input,fez::TouchControls::Mode mode,unsigned packet,bool glasses=false,unsigned anchor=0){
        unsigned serial=(packet>>17)&16383;
        if(stroke!=serial){
            stroke=serial;
            controls={};
        }
        bool side=!glasses&&mode==fez::TouchControls::Look;
        unsigned active=packet&0x7fffffffu;
        track(side&&(active&65536)&&(active>>16)==(anchor>>16)?anchor:0);
        if(packet>>31){
            // Preserve a held side view. Do not pan a map, turn the head,
            // or begin a new gesture from a repeated sample.
            if(controls.mode!=mode)cancel();
            if(glasses||mode!=fez::TouchControls::Look||!controls.held)return;
        }
        // The first sample seen by the renderer may be well into a
        // swipe. Only use the start of this exact stroke, in side view.
        if(!controls.held&&!glasses&&mode==fez::TouchControls::Look&&
           (anchor&65536)&&(anchor>>16)==(packet>>16)&&anchor!=packet)
            controls.sample(input,mode,true,anchor&255,(anchor>>8)&255);
        controls.sample(input,mode,packet&65536,packet&255,(packet>>8)&255);
    }
    void cancel(){track(0);controls.mode=fez::TouchControls::Off;}
};
}
