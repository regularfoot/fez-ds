#pragma once
// Shared RAM. The PCM ring sits below the 48 KiB ARM9 stack. The compressed
// FIFO and directory occupy the uncached 16 KiB just above its initial SP.
enum { MusicFrames=8192, MusicBlocks=16, MusicSamples=1017, MusicPeriod=698,
       MusicReset=0x465a4d52 };
#define MUSIC_PCM ((short*)0x023d0000)
#define MUSIC_FIFO ((unsigned char*)0x023e0000)
#define MUSIC_DIR ((unsigned char*)0x023e2000)
typedef struct {
    unsigned command, sent, pulled, target, gain, playing, underruns;
} MusicIPC;
#define MUSIC_IPC ((volatile MusicIPC*)0x023e4300)
