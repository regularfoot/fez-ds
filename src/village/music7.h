#pragma once
#include "music.h"

// ARM7 mixes the PCM ring on channel 6. Channels 0..5 remain available for
// simultaneous effects. Every 512-byte IMA WAV block has its own predictor.
static void musicDecode(const unsigned char* src,short* pcm,unsigned pos){
    static const unsigned short steps[]={
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,
    97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,
    724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,
    3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,
    15289,16818,18500,20350,22385,24623,27086,29794,32767
};
    static const signed char move[]={-1,-1,-1,-1,2,4,6,8};
    int value=(short)(src[0]|(src[1]<<8)),index=src[2];
    if(index>88)index=0;
    pcm[pos++&(MusicFrames-1)]=value;
    for(unsigned n=0;n<MusicSamples-1;n++){
        unsigned bits=(src[4+n/2]>>((n&1)*4))&15;
        int d=steps[index]*(int)(2*(bits&7)+1)>>3;
        value+=bits&8?-d:d;
        if(value>32767)value=32767;
        if(value< -32768)value=-32768;
        index+=move[bits&7];
        if(index<0)index=0;
        if(index>88)index=88;
        pcm[pos++&(MusicFrames-1)]=value;
    }
}
typedef struct { unsigned ready,write,last,fade; } MusicState;
static inline void musicReverse(short* samples,unsigned begin,unsigned end){
    while(begin<end){
        short v=samples[begin];
        samples[begin++]=samples[--end];
        samples[end]=v;
    }
}
// The hardware loop always starts at sample zero. On lid close keep
// the unplayed tail in order, even after the 16-bit timer rolls over.
static inline void musicHold(MusicState* s,short* pcm,unsigned now){
    unsigned elapsed=(now-s->last)&65535;
    s->ready=elapsed<s->ready?s->ready-elapsed:0;
    unsigned first=(s->write-s->ready)&(MusicFrames-1);
    if(first&&s->ready){
        musicReverse(pcm,0,first);
        musicReverse(pcm,first,MusicFrames);
        musicReverse(pcm,0,MusicFrames);
    }
    s->write=s->ready;
    s->last=s->fade=0;
}
#ifndef MUSIC_TEST
#define MUSIC_CH 0x04000460
// Timer 2 overflows at the sample rate, timer 3 counts samples. Decode time
// and the console's video frame rate do not change the playback speed.
static void musicStop(MusicState* s){
    REG32(MUSIC_CH)=0;
    REG32(0x0400010c)=0;
    REG32(0x04000108)=0;
    s->ready=s->write=s->last=s->fade=0;
    MUSIC_IPC->gain=0;
    MUSIC_IPC->playing=0;
}
static void musicSleep(MusicState* s){
    if(!MUSIC_IPC->playing)return;
    REG32(MUSIC_CH)=0;
    REG16(0x0400010a)=0;
    musicHold(s,MUSIC_PCM,REG16(0x0400010c));
    REG32(0x0400010c)=0;
    MUSIC_IPC->gain=MUSIC_IPC->playing=0;
}
static void musicTick(MusicState* s){
    volatile MusicIPC* m=MUSIC_IPC;
    if(m->command==MusicReset){
        musicStop(s);
        m->sent=m->pulled=m->target=0;
        m->command=0;
        return;
    }
    if(m->playing){
        unsigned now=REG16(0x0400010c),elapsed=(now-s->last)&65535;
        s->last=now;
        if(elapsed>=s->ready){
#ifndef FEZ_RETAIL
            ++m->underruns;
#endif
            musicStop(s);
            return;
        }
        s->ready-=elapsed;
        s->fade+=elapsed;
        unsigned step=s->fade>>5;
        s->fade&=31;
        unsigned gain=m->gain,target=m->target;
        if(step&&target!=gain){
            if(target>gain)gain=target-gain>step?gain+step:target;
            else gain=gain-target>step?gain-step:target;
            m->gain=gain;
            *(volatile unsigned char*)MUSIC_CH=gain;
        }
    }
    if(s->ready<=MusicFrames-MusicSamples-32&&m->sent!=m->pulled){
        unsigned n=m->pulled;
        musicDecode(MUSIC_FIFO+(n%MusicBlocks)*512,MUSIC_PCM,s->write);
        s->write+=MusicSamples;
        s->ready+=MusicSamples;
        m->pulled=n+1;
    }
    if(!m->playing&&s->ready>=MusicSamples*3){
        REG32(MUSIC_CH+4)=(unsigned)MUSIC_PCM;
        REG32(MUSIC_CH+8)=(-MusicPeriod)&65535;
        REG32(MUSIC_CH+12)=MusicFrames/2;
        REG32(0x0400010c)=0x00840000;
        REG32(MUSIC_CH)=0xa8400000;
        REG32(0x04000108)=0x00800000|((-2*MusicPeriod)&65535);
        m->playing=1;
    }
}
#endif
