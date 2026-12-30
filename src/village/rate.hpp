#pragma once
#ifdef FEZ_DSI
#include "../dsi/perf.h"
#include "music.h"
#include "frame_time.hpp"
#endif
namespace village {
// Count completed renders against timer 3, independently of the capped
// simulation clock. Only refresh the counter when its value or HUD changes.
struct Rate {
    bool enabled=showRate()!=0;
    unsigned last=0,ticks=0,frames=0,value=0;
    static constexpr unsigned second=32728;
#ifdef FEZ_DSI
    PerfSample sample{};
    static unsigned beginSound(){
        delivery={};
        return MUSIC_IPC->underruns;
    }
    unsigned previousGaps=beginSound();
    bool started=false;
    // The HUD keeps a one-second window even when a short turn
    // produces separate records for its two neighbouring play intervals.
    unsigned hudTicks=0,hudFrames=0;
    unsigned previousPose=~0u;
    bool finishing=false;
    // Adjacent, completed moving frames only. End a pair on a turn,
    // a camera tail, a ladder, a ledge, a scene cut, a pause or a menu.
    bool paired=false,eligible=false,air=false,marked=false;
    unsigned began=0,painted=0;
    void drawing(bool running,bool airborne){
        if(!enabled)return;
        eligible=running||sample.mode==PerfTurn;air=airborne;
        elapsedFrame={0,0,0,eligible};
        began=IO16(0x0400010c);
    }
    void swapping(){
        if(!enabled)return;
        painted=IO16(0x0400010c);marked=true;
    }
    void motion(unsigned dt,unsigned now,bool rendered){
        bool active=eligible&&marked&&rendered&&(sample.mode==PerfPlay||sample.mode==PerfLook||sample.mode==PerfTurn);
        elapsedFrame.active=false;
        if(active&&paired&&dt){
            auto& g=sample.gaps;
            ++g.pairs;g.ticks+=dt;
            // Nearest whole LCD interval at 59.83 Hz. The DS target
            // allows two refresh periods for one completed frame.
            unsigned periods=(dt+273)/547;
            if(periods>2){++g.late;g.missed+=periods-2;}
            if(dt>g.worst){
                g.worst=dt;g.air=air;
                g.draw=(painted-began)&65535;
                g.wait=(now-painted)&65535;
                g.update=(dt-g.draw-g.wait)&65535;
                // Keep all three sub-intervals from this same frame.
                // Texture uploads may wait for more than one VBlank.
                g.lower=elapsedFrame.lower;
                g.lcd=elapsedFrame.lcd;
                g.gpu=elapsedFrame.gpu;
            }
        }
        paired=active;eligible=marked=false;
    }
    struct Pose {int x,y,z,yaw,pitch;} shown{};
    bool hadView=false;
    void viewpoint(const int* pos,int yaw,int pitch){
        if(!enabled)return;
        // At VBlank the LCD has just displayed the previous projection.
        // Consume both write-one-to-clear flags once, preserving the
        // live texture, alpha and fog configuration.
        unsigned lines=IO16(0x04000320)&63;
        unsigned flags=IO16(0x04000060);
        if(flags&0x3000)IO16(0x04000060)=flags;
        if(hadView){
            auto& v=sample.lens;
            if(!v.reads||lines<v.minimum){
                v.minimum=lines;
                if(!v.underflows&&!v.overflow){
                    v.x=shown.x;v.y=shown.y;v.z=shown.z;v.yaw=shown.yaw;v.pitch=shown.pitch;
                }
            }
            if(((flags&4096)&&!v.underflows)||((flags&8192)&&!v.overflow&&!v.underflows)){
                v.x=shown.x;v.y=shown.y;v.z=shown.z;v.yaw=shown.yaw;v.pitch=shown.pitch;
            }
            ++v.reads;v.low+=lines<8;
            v.underflows+=!!(flags&4096);v.overflow+=!!(flags&8192);
        }
        shown={pos[0],pos[1],pos[2],yaw,pitch};hadView=true;
    }
    void submit(){
        if(!ticks)return;
        sample.frames=frames;sample.ticks=ticks;
        sample.underruns=MUSIC_IPC->underruns;
        delivery.gaps=sample.underruns-previousGaps;
        previousGaps=sample.underruns;
        sample.audio=delivery;
        delivery={};
        perfPush(PERF_IPC,sample);
        unsigned level=sample.level,side=sample.side,mode=sample.mode;
        sample={};frames=ticks=0;
        sample.level=level;sample.side=side;sample.mode=mode;
    }
    void context(unsigned level,unsigned side,unsigned mode,bool moving,bool turning){
        if(!enabled)return;
        finishing=false;
        if(level!=sample.level||(mode!=PerfPlay&&mode!=PerfTurn))previousPose=~0u;
        if(sample.level!=level||sample.mode!=mode||sample.side!=side){
            if(ticks)submit();
            paired=hadView=false;
        }
        sample.level=level;sample.side=side;sample.mode=mode;
        sample.moving+=moving;sample.turning+=turning;
    }
    void world(unsigned level,unsigned side,unsigned mode,bool moving,bool turning){
        if(!enabled)return;
        // Attribute the final image (side already advanced) to the
        // original side. Never join consecutive or interrupted turns.
        bool tail=finishing&&sample.level==level;
        if(mode==PerfPlay&&(turning||tail)){
            context(level,tail?sample.side:side,PerfTurn,moving,false);
            finishing=turning;
        }else context(level,side,mode,moving,turning);
    }
    void angle(unsigned pose){
        if(!enabled)return;
        // PerfTurn counts actual changes of the displayed camera, not
        // simulation ticks. Legacy modes still count frames in motion.
        if(sample.mode==PerfTurn&&previousPose!=~0u&&pose!=previousPose)++sample.turning;
        if(sample.mode==PerfTurn||sample.mode==PerfPlay)previousPose=pose;
    }
    void flush(){
        if(!enabled)return;
        finishing=false;previousPose=~0u;
        submit();paired=eligible=marked=elapsedFrame.active=false;
        PERF_IPC->flush=1;
    }
#else
    void flush(){}
    void swapping(){}
#endif
    void present(bool refresh,bool rendered=true){
        if(!enabled)return;
        unsigned now=IO16(0x0400010c);
        unsigned dt=(now-last)&65535;
        last=now;
#ifdef FEZ_DSI
        // Discard the interval spent in menus or loading a save.
        if(!started){started=true;sample={};eligible=marked=elapsedFrame.active=false;return;}
        motion(dt,now,rendered);
        if(dt>sample.worst)sample.worst=dt;
        if(dt>second/20)++sample.slow;
#endif
        ticks+=dt;
        frames+=rendered;
#ifdef FEZ_DSI
        if(ticks>=second)submit();
        hudFrames+=rendered;hudTicks+=dt;
        if(hudTicks>=second){
            value=(hudFrames*second+hudTicks/2)/hudTicks;
            hudTicks=hudFrames=0;refresh=true;
        }
#else
        if(ticks>=second){
            value=(frames*second+ticks/2)/ticks;
            ticks=frames=0;refresh=true;
        }
#endif
        if(!refresh)return;
        // 3 x 5 numerals followed by the letters FPS.
        constexpr unsigned digit[]={075557,022222,071747,071717,055711,074717,074757,071111,075757,075717};
        unsigned glyph[]={digit[value/10%10],digit[value%10],074644,075744,074717};
        for(unsigned j=0;j<9;j++){
            auto line=SUB+(2+j)*256+2;
            for(unsigned x=0;x<26;x++)line[x]=0x9001;
#ifdef FEZ_DSI
            if(PERF_IPC->error||PERF_IPC->gapError||PERF_IPC->audioError||PERF_IPC->frameError)for(int i=23;i<26;i++)line[i]=0x801f;
#endif
            if(j<2||j>=7)continue;
            for(unsigned k=0;k<5;k++)for(unsigned i=0;i<3;i++)
                if(glyph[k]&(1u<<(14-(j-2)*3-i)))line[2+k*4+(k>1?3:0)+i]=k<2?0x9fff:0xffff;
        }
    }
};
}
