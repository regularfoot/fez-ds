// The ARM7 owns the DS sound channels. ARM9 writes only complete,
// sector-aligned IMA samples to the six slots in shared RAM.
#define REG16(x) (*(volatile unsigned short*)(x))
#define REG32(x) (*(volatile unsigned*)(x))
#include "calendar.h"
#include "panel7.h"
#include "lid7.h"
#include "input_ipc.h"
#include "music7.h"
// Read-only RTC transfer. CS, clock and data are bits 2..0, with their
// output enables in bits 6..4. Release data for the reply.
#define CLOCK_PORT (*(volatile unsigned char*)0x04000138)
static void pins(unsigned value){
    CLOCK_PORT=value;
    for(volatile unsigned i=0;i<24;i++){}
}
static void clockRead(unsigned cmd,unsigned char* out,unsigned n){
    pins(0x73);pins(0x77);
    for(unsigned mask=128;mask;mask>>=1){
        unsigned value=0x74|!!(cmd&mask);
        pins(value);pins(value|2);
    }
    while(n--){
        unsigned b=0;
        for(unsigned bit=0;bit<8;bit++){
            pins(0x64);pins(0x66);
            b|=(CLOCK_PORT&1)<<bit;
        }
        *out++=b;
    }
    pins(0x62);
}
static unsigned calendarRead(void){
    unsigned char date[7],status;
    clockRead(0x65,date,7);
    clockRead(0x61,&status,1);
    return calendarSeconds(date,status);
}
static unsigned pm(unsigned reg, unsigned value){
    static unsigned control=0x0d;
    panelFault=0;
    panelByte(0x8802,reg);
    unsigned reply=panelByte(0x8002,value);
    if(panelFault)return control;
    control=(reg&128)?reply:value;
    return reply;
}
#ifdef FEZ_DSI
#include "../dsi/power.h"
#include "../dsi/mailbox.h"
#ifndef FEZ_RETAIL
#include "../dsi/perf.h"
#endif
void storage_start(void);
_Bool storage_wake(void);
#ifndef FEZ_RETAIL
void storage_finish(volatile PerfQueue*,unsigned);
#endif
#include "../dsi/pm_bus.h"
static void checkPower(unsigned frame){
    if(!REG32(0x04004008))return;
    if(POWER_STATE&PowerSafe){
        unsigned request=POWER_STATE;
#ifndef FEZ_RETAIL
        storage_finish(PERF_IPC,REG32(0x023e4040));
#endif
        if(POWER_STATE!=request)return; // ARM9 cancelled a late reply
        unsigned volume=REG16(0x04000500);
        REG16(0x04000500)=0;
        if(request&PowerOff)pm(0,pm(128,0)|0x40);
        else (void)pmReboot();
        // Keep the SD bus idle until reset. Recover instead of hanging
        // if a loader has blocked access to the power chip.
        unsigned short then=REG16(0x04000100);
        unsigned guard=10000000;
        while((unsigned short)(REG16(0x04000100)-then)<16384&&--guard){}
        REG16(0x04000500)=volume;
        POWER_STATE=0;
        return;
    }
    if(POWER_STATE)return;
    // DSi AUXIF bit 6 is latched even though this service polls. Also
    // sample every eight frames in case firmware did not enable the IRQ.
    if(!(REG32(0x0400021c)&64)&&(frame&7))return;
    REG32(0x0400021c)=64;
    int event=transferPM(0x10,-1);
    POWER_STATE=powerAction((unsigned)event);
}
void storage_tick(unsigned canLog);
#endif
// Hardware sleep is entered from ARM7, after the entire display and
// card pipelines are parked. Do not stop ARM7 while ARM9 still needs it.
static int sleepBusy(void){
#ifdef FEZ_DSI
    return POWER_STATE||STORAGE->command||MUSIC_REQUEST->state==MusicReading||
        TURN_REQUEST->state==TurnReading||MUSIC_IPC->command==MusicReset;
#else
    return MUSIC_IPC->command==MusicReset;
#endif
}
#if defined(FEZ_WAKE_DIAG) && defined(FEZ_DSI)
#include "../dsi/wake_trace.h"
static unsigned wakeSeen,wakeTicks,traceFailed;
static void wakeSave(unsigned event){
    volatile WakeTrace* w=WAKE_TRACE;
    if(traceFailed||STORAGE->ready!=DS_READY)return;
#ifdef FEZ_DS_MEDIA
    const unsigned rom=0;
#else
    const unsigned rom=1;
#endif
    const unsigned v[WakeColumns]={
        REG32(0x023e4040),11,rom,w->cycle,event,w->arm7,w->arm9,w->wait,w->fail7,w->fail9,
        INPUT_IPC->hinge,INPUT_IPC->parked,INPUT_IPC->opened,INPUT_IPC->control,
        DOOR_IPC->ioErrors,STORAGE->command,MUSIC_IPC->playing,MUSIC_IPC->pulled,
        MUSIC_IPC->underruns,REG16(0x04000006),w->scan9,w->ie,w->returnFlags,w->aux,
        w->auxReturn,REG32(0x04004008)?REG32(0x04000218):0,
        !!(REG32(0x04004008)&0x8000),INPUT_IPC->sleeps,INPUT_IPC->wakes
    };
    if(!wakeRecord(v)){traceFailed=1;w->fail7=82;}
}
static void wakeClose(void){
    volatile WakeTrace* w=WAKE_TRACE;
    w->active=0;
    ++w->cycle;
    w->arm9=w->wait=w->fail9=w->scan9=w->returnFlags=w->auxReturn=0;
    w->fail7=traceFailed?82:0;
    w->ie=REG32(0x04000210);
    w->aux=REG32(0x04004008)?REG32(0x0400021c):0;
    wakeSeen=wakeTicks=0;
    w->arm7=1;
    w->active=1;
}
// Observe progress without waiting for VBlank or requesting anything from
// ARM9. At most one delayed snapshot while waiting for the first menu.
static void wakeWatch(void){
    volatile WakeTrace* w=WAKE_TRACE;
    if(!w->active)return;
    if(!w->fail7&&DOOR_IPC->error>=2)w->fail7=83;
    if(w->arm7==13&&MUSIC_IPC->playing)w->arm7=14;
    if(wakeTicks<24000)++wakeTicks;
    if(sleepBusy()||STORAGE->ready==DS_FAILED)return;
    if(w->arm9>=11&&!(wakeSeen&1)){
        wakeSeen|=1;wakeSave(WakeMenu);
    }else if(w->arm9>=13){
        wakeSave(WakeContinue);w->active=0;
    }else if(!(wakeSeen&3)&&(wakeTicks==24000||w->fail9)){
        wakeSeen|=2;wakeSave(WakeSlow);
    }
}
#define WAKE7(n) (WAKE_TRACE->arm7=(n))
#else
#define WAKE7(n) ((void)0)
#endif
typedef struct { unsigned ie,volume,power,waiting; } SleepState;
static void sleepBias(unsigned enabled){
    register unsigned target __asm__("r0")=enabled;
    register unsigned interval __asm__("r1")=0x400;
    __asm__ volatile("swi 0x080000":"+r"(target),"+r"(interval)::"r2","r3","r12","lr","cc","memory");
}
#define HINGE_IRQ (1u<<22)
static void sleepStart(SleepState* state){
    if(state->waiting)return;
    state->power=pm(128,0);
    if(state->power&0x40)return;
#if defined(FEZ_WAKE_DIAG) && defined(FEZ_DSI)
    WAKE7(2);
    wakeSave(WakePark); // Safe, idle checkpoint before the physical sleep.
    if(!(REG16(0x04000136)&128))return;
#endif
    WAKE7(3);
    state->ie=REG32(0x04000210);
    state->volume=REG16(0x04000500);
    REG16(0x04000500)=0;
    if(REG16(0x04000304)&1)sleepBias(0);
    pm(0,lidStandby(state->power));
    INPUT_IPC->standby=pm(128,0);
    // The wake interrupt must stay enabled until the physical opening.
    // Some BIOS implementations finish SWI 7 before the clocks stop.
    REG32(0x04000210)=HINGE_IRQ;
    REG32(0x04000214)=HINGE_IRQ;
    state->waiting=1;
    if(REG16(0x04000136)&128){
#ifdef FEZ_DSI
        // Keep ARM9 off main RAM during the clock transition. This is
        // a bounded pre-sleep exchange. A missing reply leaves the
        // service running so it can still handle an opening.
        unsigned guard=400000;
        REG16(0x04000180)=LidQuiet<<8;
        while((REG16(0x04000180)&15)!=LidQuietAck&&--guard){}
        if(!guard||!(REG16(0x04000136)&128)){
            REG16(0x04000180)=0;
#ifdef FEZ_WAKE_DIAG
            if(!guard)WAKE_TRACE->fail7=84;
#endif
            return;
        }
        unsigned auxIE=0,twl=REG32(0x04004008);
        if(twl){auxIE=REG32(0x04000218);REG32(0x04000218)=0;}
#endif
        state->waiting=2;
#ifndef FEZ_RETAIL
        ++INPUT_IPC->sleeps;
#endif
        WAKE7(4);
        __asm__ volatile("swi 0x070000":::"r0","r1","r2","r3","r12","lr","cc","memory");
#if defined(FEZ_WAKE_DIAG) && defined(FEZ_DSI)
        WAKE_TRACE->returnFlags=REG32(0x04000214);
        WAKE_TRACE->auxReturn=REG32(0x04004008)?REG32(0x0400021c):0;
        WAKE7(5);
#endif
#ifdef FEZ_DSI
        if(twl)REG32(0x04000218)=auxIE;
#endif
    }
}
static void sleepFinish(SleepState* state){
    if(!state->waiting)return;
    WAKE7(6);
    // Settle the panel rails before restoring the lights or using SPI.
    if(state->waiting==2){
        register unsigned delay __asm__("r0")=838000;
        __asm__ volatile("swi 0x030000":"+r"(delay)::"r1","r2","r3","r12","lr","cc","memory");
    }
    REG32(0x04000214)=HINGE_IRQ;
    REG32(0x04000210)=state->ie;
    WAKE7(7);
    pm(0,state->power);
    if(REG16(0x04000304)&1)sleepBias(1);
    REG16(0x04000500)=state->volume;
    WAKE7(8);
#ifdef FEZ_DSI
    REG16(0x04000180)=0;
#endif
    state->waiting=0;
#ifndef FEZ_RETAIL
    INPUT_IPC->wakes=INPUT_IPC->sleeps;
#endif
}
void service(void){
    REG16(0x04000208)=0;
    REG16(0x04000304)|=1;
    unsigned control=pm(128,0);
    pm(0,(control|1)&~2u);
    REG16(0x04000504)=512;
    REG16(0x04000500)=0x807f;
    volatile unsigned *box=(void*)0x023e4000;
    unsigned frames=0,line=0,hinge=0;
    LidLights lights={0,0};
    LidSleep sleep={0,0,0};
    SleepState state={0};
    INPUT_IPC->touch=INPUT_IPC->anchor=INPUT_IPC->hinge=0;
    INPUT_IPC->opened=INPUT_IPC->resumed=INPUT_IPC->parked=INPUT_IPC->panAnchor=0;
#ifdef FEZ_DSI
    REG16(0x04000180)=0;
#endif
#ifndef FEZ_RETAIL
    INPUT_IPC->sleeps=INPUT_IPC->wakes=0;
#endif
    INPUT_IPC->standby=0;
    INPUT_IPC->control=pm(128,0);
    Panel panel;
    panelStart(&panel);
    MusicState music;
    MUSIC_IPC->sent=MUSIC_IPC->pulled=0;
#ifndef FEZ_RETAIL
    MUSIC_IPC->underruns=0;
#endif
    musicStop(&music);
    box[16]=calendarRead();
#ifdef FEZ_DSI
    if(REG32(0x04004008))REG32(0x04000218)|=64;
    storage_start();
#endif
    for(;;){
        unsigned switches=REG16(0x04000136);
        unsigned closed=(switches>>7)&1;
        if(closed!=(hinge&1)){
#if defined(FEZ_WAKE_DIAG) && defined(FEZ_DSI)
            if(closed)wakeClose();
#endif
            if(closed)INPUT_IPC->touch=INPUT_IPC->anchor=panelRelease(&panel);
            else{
#ifdef FEZ_DSI
                unsigned checkCard=state.waiting==2&&STORAGE->ready==DS_READY;
#endif
                sleepFinish(&state);
#ifdef FEZ_DSI
#ifdef FEZ_WAKE_DIAG
                // The diagnostic panel must be visible even when the SD
                // controller stalls. Keep ARM9 parked and the PCM muted.
                if(!(REG16(0x04000136)&128)){
                    unsigned lightsNow=pm(128,0);
                    if(!(lightsNow&0x40))pm(0,(lightsNow&~12u)|lights.prior);
                    INPUT_IPC->control=pm(128,0);
                }
                WAKE7(9);
#endif
                // Keep the odd hinge published until the first physical read
                // finishes. Nothing can restart the audio loop or issue a save.
                if(checkCard&&!storage_wake()){
#ifndef FEZ_RETAIL
                    ++DOOR_IPC->ioErrors;
#endif
                    STORAGE->ready=DS_FAILED;
#ifdef FEZ_WAKE_DIAG
                    WAKE_TRACE->fail7=81;
#endif
                }
#ifdef FEZ_WAKE_DIAG
                WAKE7(10);
                if(checkCard&&STORAGE->ready==DS_READY)wakeSave(WakeCard);
                WAKE7(11);
#endif
#endif
                // The user can close it again while the rails settle.
                // Keep both lights and the ARM9 wait in their old state.
                if(REG16(0x04000136)&128){
#if defined(FEZ_WAKE_DIAG) && defined(FEZ_DSI)
                    unsigned ctl=pm(128,0);
                    if(!(ctl&0x40))pm(0,ctl&~12u);
                    INPUT_IPC->control=pm(128,0);
#endif
                    sleep.quiet=sleep.attempted=0;
                    line=REG16(0x04000006);
                    continue;
                }
            }
            unsigned before=pm(128,0),after=lidControl(&lights,before,closed);
            if(before!=after)pm(0,after);
            INPUT_IPC->control=pm(128,0);
            if(!closed)WAKE7(12);
            INPUT_IPC->hinge=++hinge;
            if(closed){
                for(unsigned j=0;j<6;j++)REG32(0x04000400+16*j)=0;
                musicSleep(&music);
            }
        }
        // Keep servicing SD and handshakes even while ARM9 is paused.
        // The game consumes the opening edge after it returns to its loop.
        // Never start repeating the PCM tail ahead of its producer.
        unsigned audioReady=!closed&&INPUT_IPC->resumed==hinge;
#ifdef FEZ_DSI
        audioReady=audioReady&&STORAGE->ready!=DS_FAILED;
#endif
#if defined(FEZ_WAKE_DIAG) && defined(FEZ_DSI)
        if(audioReady&&WAKE_TRACE->arm7==12)WAKE7(13);
#endif
        if(audioReady||MUSIC_IPC->command==MusicReset)musicTick(&music);
        box[0]=(~switches)&3;
        unsigned next=REG16(0x04000006);
        if(next<line){
#ifdef FEZ_DSI
            checkPower(frames);
#endif
            if(!closed){
                // Save the actual start point across slow ARM9 frames.
                // Publish the serial-tagged anchor before the sample.
                panelTrack(&panel,INPUT_IPC->panAnchor);
                unsigned point=panelScan(&panel);
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
                if(panelFault)++DOOR_IPC->spiErrors;
#endif
                INPUT_IPC->anchor=panel.anchor;
                INPUT_IPC->touch=point;
            }else if(lidReady(&sleep,hinge,INPUT_IPC->parked,sleepBusy())){
                sleepStart(&state);
                // Recheck the real switch before allowing audio or SD.
                line=REG16(0x04000006);
                continue;
            }
            if(++frames>=60){
                frames=0;
                unsigned stamp=calendarRead();
                if(stamp)box[16]=stamp;
            }
        }
        line=next;
        for(unsigned i=0;i<6;i++){
            unsigned base=0x04000400+16*i;
            unsigned cmd=box[1+i];
            if(!cmd)continue;
            REG32(base)=0;
            if(cmd!=1&&!closed){
                REG32(base+4)=0x023e5000+15360*i;
                REG32(base+8)=(-box[8+i])&65535;
                REG32(base+12)=cmd&65535;
                REG32(base)=0xd0000000|((cmd>>16)&127)|((cmd&0x7f000000)>>8);
            }
            box[1+i]=0;
        }
#ifdef FEZ_DSI
        storage_tick(!MUSIC_IPC->playing||music.ready>=5*MusicSamples);
#ifdef FEZ_WAKE_DIAG
        if(!closed)wakeWatch();
#endif
#endif
        for(volatile int j=0;j<320;j++){}
    }
}
