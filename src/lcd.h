#pragma once
#include "dsi/wake_trace.h"
#define IO16(a) (*(volatile unsigned short *)(a))
#define IO32(a) (*(volatile unsigned int *)(a))
#define IO8(a)  (*(volatile unsigned char *)(a))
#define MAIN ((volatile Ink*)0x06000000)
#define SUB ((volatile Ink*)0x06200000)
static inline void lcdLevel(unsigned int base,unsigned int brightness) {
    // Mode 5, BG3 direct colour, 256 x 256, one pixel per screen pixel.
    IO16(base+0x0e)=0x4084;
    IO32(base+0x30)=0x100;
    IO32(base+0x34)=0x01000000;
    IO32(base+0x38)=IO32(base+0x3c)=0;
    IO16(base+0x50)=0;
    IO16(base+0x6c)=brightness;
    IO32(base)=0x10805;
}
static void lcd(unsigned int base) {
    lcdLevel(base,0);
}
static void copy(volatile Ink *dst,const Ink *src) {
    // DMA3, 32-bit incrementing source/destination, blocking transfer.
#if (defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)) && defined(__arm__)
    // The title page may still be in the ARM9 write buffer.
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4"::"r"(0):"memory");
#endif
    IO32(0x040000d4)=(unsigned int)src;
    IO32(0x040000d8)=(unsigned int)dst;
    IO32(0x040000dc)=0x84000000|(256*192/2);
#if (defined(FEZ_WAKE_DIAG) || defined(FEZ_RETAIL)) && defined(FEZ_FULL)
    unsigned guard=2000000;
    while(IO32(0x040000dc)&0x80000000u)if(!--guard){WAKE9(0,91);return;}
#else
    while(IO32(0x040000dc)&0x80000000u) {}
#endif
}
#include "village/frame_time.hpp"
#if (defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)) && defined(__cplusplus) && defined(__arm__)
#include "dsi/power.h"
#endif
#ifdef FEZ_FULL
#include "village/input_ipc.h"
// The service increments this counter for each physical lid edge.
// Check at VBlank too, including movies, menus and long GPU uploads.
#if defined(FEZ_WAKE_DIAG) || defined(FEZ_RETAIL)
__attribute__((noinline,noclone,optimize("Os")))
static unsigned lidWait(){
#else
static inline unsigned lidWait(){
#endif
    unsigned n;
#ifdef FEZ_WAKE_DIAG
    unsigned seen=~0u;
#endif
    do {
#if (defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)) && defined(__cplusplus) && defined(__arm__)
        if(POWER_STATE)dsiPower::respond(POWER_STATE);
#endif
        n=INPUT_IPC->hinge;
        // Park only after the current ARM9 work, including any card
        // access, is finished. ARM7 still owns the final sleep decision.
        if(!(n&1))break;
        if(INPUT_IPC->parked!=n)INPUT_IPC->parked=n;
#if (defined(FEZ_DSI) || defined(FEZ_DS_MEDIA)) && defined(__arm__)
        if((IO16(0x04000180)&15)==LidQuiet){
            // Drain the write buffer before committing to the stop. The
            // hot loop uses only the IPC register and CPU registers. On
            // a missed release fall back to checking the actual edge.
            unsigned guard=32000000;
            asm volatile("mcr p15, 0, %0, c7, c10, 4"::"r"(0):"memory");
            IO16(0x04000180)=LidQuietAck<<8;
            while((IO16(0x04000180)&15)==LidQuiet&&--guard){}
            IO16(0x04000180)=0;
            if(!guard)WAKE9(0,95);
            continue;
        }
#endif
#ifdef FEZ_WAKE_DIAG
        if(seen!=WAKE_TRACE->arm7){
            seen=WAKE_TRACE->arm7;
            WAKE9(1,0);
        }
#endif
    }while(1);
    // A close can land in blank(), not necessarily in lidOpened().
    // Acknowledge before touching a frame, but keep the opening pending
    // and PCM silent until the game consumes this exact edge.
    if(INPUT_IPC->opened!=n){
        INPUT_IPC->opened=n;
        WAKE9(2,0);
    }
    return n;
}
static inline bool lidOpened(){
    auto n=lidWait();
    if(n==INPUT_IPC->resumed)return false;
    INPUT_IPC->resumed=n;
    WAKE9(3,0);
    return true;
}
#endif
static void blank(void) {
#ifdef FEZ_FULL
    lidWait();
    WAKE_PATH(21);
#endif
#if defined(FEZ_DSI) && defined(__cplusplus) && !defined(FEZ_RETAIL)
    village::Interval wait(village::elapsedFrame.lcd);
#endif
#if (defined(FEZ_WAKE_DIAG) || defined(FEZ_RETAIL)) && defined(FEZ_FULL)
    // The test must also report a stopped LCD counter. Use an iteration
    // budget independent of both timers and the interrupt being tested.
    unsigned guard=2000000;
    while(IO16(0x04000006)>=192)if(!--guard){WAKE9(0,92);return;}
    while(IO16(0x04000006)<192)if(!--guard){WAKE9(0,93);return;}
#else
    while(IO16(0x04000006)>=192) {}
    while(IO16(0x04000006)<192) {}
#endif
}
