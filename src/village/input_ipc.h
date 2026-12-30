#pragma once
// Shared, uncached words after the RTC and before StorageRequest.
// ARM9 publishes parked at a safe wait and consumes an opening once.
// ARM7 tags the sample and anchor with the same contact serial.
typedef struct {
    unsigned touch,hinge,opened,power,parked;
    unsigned sleeps,wakes,standby,control,anchor;
    // The exact stroke ARM9 is using as a side-view camera stick.
    unsigned panAnchor;
    // opened acknowledges receipt, resumed releases audio from the game loop.
    unsigned resumed;
} InputIPC;
// Only the two SD builds use IPCSYNC. The nibbles do not require a
// FIFO, an IRQ handler or shared RAM while ARM7 switches off the clocks.
enum { LidQuiet=5, LidQuietAck=10 };
#define INPUT_IPC_ADDR 0x023e4044u
#define INPUT_IPC ((volatile InputIPC*)INPUT_IPC_ADDR)
typedef char CheckInputRange[INPUT_IPC_ADDR+sizeof(InputIPC)<=0x023e4080u?1:-1];
