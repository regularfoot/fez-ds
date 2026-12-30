#pragma once
#include "panels.hpp"
#include <math.h>

#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
namespace cards {
// Same face and angular speed as the save notice. A complete turn of a
// solid square looks identical every quarter turn.
struct SaveIndicator {
    unsigned generation;
    unsigned short stamp=0,age=0;
    bool pending=false;
    static constexpr unsigned Red=0x801f;
    static void notice(Ink* image,unsigned time){
        int c=int(cosf(time*.05f)*256),s=int(sinf(time*.05f)*256);
        for(int y=-10;y<10;y++)for(int x=-10;x<10;x++){
            int u=(2*x+1)*c+(2*y+1)*s,v=(2*y+1)*c-(2*x+1)*s;
            image[(56+y)*256+128+x]=unsigned(u+3584)<7168&&unsigned(v+3584)<7168?Red:0xffff;
        }
    }

    // The journal selects verified commits for on-screen feedback.
    // Wait for a door fade to finish instead of wasting it on a black LCD.
    __attribute__((noinline)) void show(unsigned committed,bool visible){
        if(committed!=generation){generation=committed;pending=true;}
        if(!pending&&!age)return;
        if(!visible||(top.id!=~0u&&top.d.h>128&&top.d.w>192))return;
        unsigned now=IO16(0x0400010c);
        if(pending){
            age=age?3273:1;
            pending=false;
        }else{
            unsigned n=age+((now-stamp)&65535);
            if(n>=22910){age=0;return;}
            age=n;
        }
        stamp=now;
        // The last 16 x 16 tile and OAM entry share the top UI bank.
        // Leave the speech objects alone and clear stale menu sprites.
        if(!(IO32(0x04000000)&0x1000)){
            top.allocate();
            for(unsigned i=0;i<127;i++)IO16(0x07000000+8*i)=0x200;
        }
        auto dst=reinterpret_cast<volatile Ink*>(Top::pixels()+176*256+240);
        for(unsigned y=0;y<16;y++)for(unsigned x=0;x<16;x++)
            dst[y*256+x]=x&&x<15&&y&&y<15?Red:0;
        unsigned fade=age<11455?age:22910-age;
        unsigned alpha=fade>=3273?15:1+(fade*14)/3273;
        float angle=age*(3.f/32728);
        int c=int(cosf(angle)*256),s=int(sinf(angle)*256);
        IO16(0x070003e6)=c;IO16(0x070003ee)=s;
        IO16(0x070003f6)=-s;IO16(0x070003fe)=c;
        IO16(0x070003f8)=0x0f00|(166-16);
        IO16(0x070003fa)=0x4000|(31<<9)|(229-16);
        IO16(0x070003fc)=(alpha<<12)|(176*4+240/8);
        IO32(0x04000000)=(IO32(0x04000000)&~0x40u)|0x1020;
    }
};
}
#pragma GCC pop_options
