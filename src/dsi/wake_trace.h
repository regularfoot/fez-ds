#pragma once
// Only the diagnostic cartridges use this uncached gap. Storage ends
// at 0x023e4098, the ARM9 handoff table starts at 0x023e4100.
enum { WakePark=1, WakeCard, WakeMenu, WakeContinue, WakeSlow };
typedef struct {
    unsigned cycle,arm7,arm9,wait,fail7,fail9;
    unsigned ie,returnFlags,aux,auxReturn;
    unsigned scan9,active;
} WakeTrace;
#define WAKE_TRACE ((volatile WakeTrace*)0x023e40a0u)
typedef char CheckWakeSize[sizeof(WakeTrace)<=0x60?1:-1];
enum { WakeColumns=29 };
int wakeRecord(const unsigned values[WakeColumns]);

#if defined(FEZ_WAKE_DIAG) && !defined(ARM7) && defined(__arm__) && defined(FEZ_FULL)
// Two process markers and a current wait, directly on the lower bitmap.
// This path takes no locks and does not need SD, DMA, timers or VBlank.
__attribute__((noinline,optimize("Os"),target("thumb")))
static void wakePanel(unsigned marker,unsigned wait){
    volatile WakeTrace* w=WAKE_TRACE;
    if(!w->active)return;
    w->scan9=*(volatile unsigned short*)0x04000006;
    if(marker)w->arm9=marker;
    if(wait>=90)w->fail9=wait;
    w->wait=wait;
    unsigned a=w->arm7,b=w->arm9;
    if(w->fail7==81)a=81;
    else if(w->fail7&&!wait)wait=w->fail7;
    if(w->fail9)wait=w->fail9;
    // 3 x 5 digits, cyan 7xx, yellow 9xx and white wait/error.
    static const unsigned short digits[10]={0x7b6f,0x249a,0x73e7,0x79e7,0x49ed,0x79cf,0x7bcf,0x4927,0x7bef,0x79ef};
    unsigned char text[]={7,(unsigned char)(a/10),(unsigned char)(a%10),
        9,(unsigned char)(b/10),(unsigned char)(b%10),
        (unsigned char)(wait/10),(unsigned char)(wait%10)};
    volatile unsigned short* lcd=(volatile unsigned short*)0x06200000;
    for(unsigned i=0;i<8;i++){
        unsigned bits=digits[text[i]%10],ink=i<3?0xffe0:i<6?0x83ff:0xffff;
        unsigned x=2+10*i+(i>=3?4:0)+(i>=6?4:0);
        for(unsigned v=0;v<14;v++)for(unsigned u=0;u<10;u++){
            unsigned inside=u>=2&&u<8&&v>=2&&v<12;
            lcd[(v+2)*256+x+u]=inside&&(bits&(1u<<((v/2-1)*3+(u/2-1))))?ink:0x8000;
        }
    }
}
#define WAKE9(stage,wait) wakePanel(stage,wait)
// Substeps between receipt in a display wait and delivery to the game.
#define WAKE_PATH(id) do { if(WAKE_TRACE->arm9==2)WAKE9(0,id); } while(0)
#else
#define WAKE_PATH(id) ((void)0)
#define WAKE9(stage,wait) ((void)0)
#endif
