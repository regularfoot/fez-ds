#pragma once
// Five counters and eight short records in the unused
// uncached gap between the streaming requests and performance queue.
enum { DoorBegin=1, DoorEnter, DoorChanged, DoorReady, DoorStopped, DoorCapacity=8 };
typedef struct {
    unsigned char from,to,side,stage,room,flags;
    unsigned short ticks;
    unsigned serial;
} DoorSample;
typedef struct {
    unsigned head,tail,error,ioErrors,spiErrors;
    DoorSample rows[DoorCapacity];
} DoorQueue;
#define DOOR_IPC ((volatile DoorQueue*)0x023e4380u)
#ifdef __cplusplus
static_assert(0x023e4380+sizeof(DoorQueue)<=0x023e4400);
#endif
void doorStart(volatile DoorQueue*);
int doorStep(volatile DoorQueue*,unsigned);
// Uncached IPC after MusicIPC, before the first SFX voice at 0x023e5000.
// Single producer (game) and consumer (SD service). No input or save data.
enum { PerfCapacity=16, PerfHz=32728, PerfPlay=0, PerfLook, PerfMap, PerfBag, PerfStory, PerfTurn };
// Ticks run at PerfHz. The worst interval carries three contiguous
// phases. The third includes both LCD synchronization and transfer.
typedef struct {
    unsigned pairs,ticks,late,missed,worst,air,update,draw,wait;
    unsigned lower,lcd,gpu;
} PerfGaps;
typedef struct {
    unsigned blocks,gaps,demand,prefetch,hits,errors,worst,completed,failed,worstRead;
} PerfAudio;
// The sticky error flags cover the period between two LCD samples.
// A zero reserve by itself does not prove a scanline underrun.
typedef struct {
    unsigned reads,minimum,low,underflows,overflow;
    int x,y,z,yaw,pitch;
} PerfLens;
typedef struct {
    unsigned level,side,mode,frames,ticks,worst,slow,moving,turning,underruns;
    PerfGaps gaps;
    PerfAudio audio;
    PerfLens lens;
} PerfSample;
typedef struct {
    unsigned head,tail,flush,error,lost,gapError,audioError,frameError,lensError;
    PerfSample rows[PerfCapacity];
} PerfQueue;
#define PERF_IPC ((volatile PerfQueue*)0x023e4400)
#ifdef __cplusplus
static_assert(sizeof(PerfQueue)<=0xc00);
// ARM9 records per-sample deltas. Only the ARM7 SD service opens logs.
inline PerfAudio delivery{};
inline void perfPush(volatile PerfQueue* queue,const PerfSample& sample){
    if(queue->error)return;
    unsigned h=queue->head;
    if(h-queue->tail>=PerfCapacity){++queue->lost;return;}
    auto& p=queue->rows[h%PerfCapacity];
    p.level=sample.level;p.side=sample.side;p.mode=sample.mode;
    p.frames=sample.frames;p.ticks=sample.ticks;p.worst=sample.worst;
    p.slow=sample.slow;p.moving=sample.moving;p.turning=sample.turning;
    p.underruns=sample.underruns;
    auto& d=p.gaps;const auto& g=sample.gaps;
    d.pairs=g.pairs;d.ticks=g.ticks;d.late=g.late;d.missed=g.missed;d.worst=g.worst;
    d.air=g.air;d.update=g.update;d.draw=g.draw;d.wait=g.wait;
    d.lower=g.lower;d.lcd=g.lcd;d.gpu=g.gpu;
    auto& b=p.audio;const auto& a=sample.audio;
    b.blocks=a.blocks;b.gaps=a.gaps;b.demand=a.demand;b.prefetch=a.prefetch;
    b.hits=a.hits;b.errors=a.errors;b.worst=a.worst;
    b.completed=a.completed;b.failed=a.failed;b.worstRead=a.worstRead;
    auto& l=p.lens;const auto& v=sample.lens;
    l.reads=v.reads;l.minimum=v.minimum;l.low=v.low;l.underflows=v.underflows;l.overflow=v.overflow;
    l.x=v.x;l.y=v.y;l.z=v.z;l.yaw=v.yaw;l.pitch=v.pitch;
#ifdef __arm__
    asm volatile("mcr p15, 0, %0, c7, c10, 4"::"r"(0):"memory");
#endif
    queue->head=h+1;
}
#endif
