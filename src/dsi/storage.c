// One owner of the filesystem. Save journals and opt-in statistics use separate files.
#include "ff.h"
#include "diskio.h"
#include "mailbox.h"
#include <stdbool.h>
#include <string.h>
#ifndef FEZ_RETAIL
#include "perf.h"
#include "wake_trace.h"
void perfStart(volatile PerfQueue* q);
bool perfStep(volatile PerfQueue* q,unsigned clock);
#endif

enum { SaveSize=8192 };
static FATFS volume;
static FIL game, music, journal[3];
static bool musicOpen;
static LBA_t headerSector;
static BYTE headerCopy[512];
static DWORD extents[1024];
static bool mounted, writable[3],absent[3];
static bool open_save(unsigned slot,bool create){
#ifdef FEZ_DS_MEDIA
    static const char *paths[]={"/roms/saves/FEZDS1.SAV","/roms/saves/FEZDS2.SAV","/roms/saves/FEZDS3.SAV"};
#else
    static const char *paths[]={"/roms/saves/FezDSi.sav","/roms/saves/FezDSi2.sav","/roms/saves/FezDSi3.sav"};
#endif
    const char *path=paths[slot];
    FIL *out=journal+slot;
    FRESULT result=f_open(out,path,FA_READ|FA_WRITE);
    absent[slot]=result==FR_NO_FILE;
    if(absent[slot]){
        if(!create)return true;
        if(f_open(out,path,FA_READ|FA_WRITE|FA_CREATE_NEW)!=FR_OK)return false;
        absent[slot]=false;
        BYTE clear[512];
        memset(clear,0xff,sizeof clear);
        for(unsigned n=0;n<SaveSize;n+=sizeof clear){
            UINT written=0;
            if(f_write(out,clear,sizeof clear,&written)!=FR_OK||written!=sizeof clear)return false;
        }
        if(f_sync(out)!=FR_OK)return false;
    }else if(result!=FR_OK)return false;
    return f_size(out)==SaveSize;
}
// The bare-metal launcher has no CRT to split libnds _arg into argv.
#ifdef STORAGE_TEST
const char *launchCommand;
unsigned launchLength;
#endif
static const char *launch_path(void){
#ifndef STORAGE_TEST
    const volatile unsigned *args=(const volatile unsigned *)0x02fffe70;
    if(args[0]!=0x5f617267)return NULL;
    unsigned address=args[1],launchLength=args[2];
    if(address<0x02000000||address>=0x03000000||launchLength>0x03000000-address)return NULL;
    const char *launchCommand=(const char *)address;
#endif
    const char *p=launchCommand;
    unsigned n=launchLength;
    if(!p||!n)return NULL;
    if(n>=4&&!memcmp(p,"sd:/",4)){p+=3;n-=3;}
    if(*p!='/')return NULL;
    for(unsigned i=1;i<n&&i<1024;i++){
        if(!p[i])return i>4&&p[i-4]=='.'&&(p[i-3]|32)=='n'&&
            (p[i-2]|32)=='d'&&(p[i-1]|32)=='s'?p:NULL;
        if(p[i]==':'||p[i]=='\\'||(p[i]=='/'&&p[i-1]=='/'))return NULL;
    }
    return NULL;
}
bool storage_open(void){
    mounted=false;
    const char *launch=launch_path();
    if(f_mount(&volume,"",1)!=FR_OK)return false;
#ifdef FEZ_DS_MEDIA
    const char* path=launch?launch:"/roms/FEZ-DS.nds";
    const char* code="FZDC";
#else
    const char* path=launch?launch:"/roms/FEZ-DSi.nds";
    const char* code="FZDI";
#endif
    FRESULT opened=f_open(&game,path,FA_READ);
#ifndef FEZ_DS_MEDIA
    if(!launch&&opened==FR_NO_FILE){
        path="/roms/Fez.nds";
        opened=f_open(&game,path,FA_READ);
    }
#endif
    if(opened!=FR_OK)return false;
    BYTE title[16]; UINT got=0;
    if(f_read(&game,title,sizeof title,&got)!=FR_OK||got!=sizeof title||memcmp(title+12,code,4))return false;
    // The short title read populated this handle's private sector buffer.
    // Keep an independent copy. FatFs may reuse the buffer during play.
    headerSector=game.sect;
    memcpy(headerCopy,game.buf,sizeof headerCopy);
    // FatFs caches the cluster chain. Fragmented files still work if the table fills.
    game.cltbl=extents;
    extents[0]=sizeof extents/sizeof *extents;
    if(f_lseek(&game,CREATE_LINKMAP)!=FR_OK)game.cltbl=NULL;
    // Independent seek position, shared read-only cluster map. Failure
    // to open the second handle must not disable normal ROM access.
    musicOpen=f_open(&music,path,FA_READ)==FR_OK;
    if(musicOpen)music.cltbl=game.cltbl;
    mounted=true;
    // Looking at the menu must never create a journal.
    for(unsigned i=0;i<3;i++)writable[i]=open_save(i,false);
    return true;
}
// ARM9 is still parked and the PCM channel is stopped. Probe the actual
// medium, bypassing FatFs caches so a transient failure cannot poison the
// live music/ROM handles. Never remount over an open journal or retry writes.
bool storage_wake(void){
    if(!mounted)return false;
    DWORD buffer[sizeof headerCopy/sizeof(DWORD)];
    DRESULT result=disk_read(0,(BYTE*)buffer,headerSector,1);
    if(result!=RES_OK){
#if defined(FEZ_WAKE_DIAG) && !defined(STORAGE_TEST) && !defined(FEZ_RETAIL)
        WAKE_TRACE->arm7=21;
#endif
        if(disk_initialize(0)==0){
#if defined(FEZ_WAKE_DIAG) && !defined(STORAGE_TEST) && !defined(FEZ_RETAIL)
            WAKE_TRACE->arm7=22;
#endif
            result=disk_read(0,(BYTE*)buffer,headerSector,1);
        }
    }
    if(result==RES_OK&&!memcmp(buffer,headerCopy,sizeof headerCopy))return true;
    mounted=false;
    return false;
}
// Independent, two-byte 8.3 preferences. Reads never create a file.
static bool preference_io(unsigned op,unsigned pos,void* data,unsigned n){
    if(n!=2||pos)return false;
    bool zoom=op==DS_ZOOM_READ||op==DS_ZOOM_WRITE;
    bool write=op==DS_LANG_WRITE||op==DS_ZOOM_WRITE;
    const unsigned char* text=data;
    if(write){
        if(zoom){
            if(text[0]!='Z'||text[1]<'0'||text[1]>'4')return false;
        }else for(unsigned i=0;i<2;++i)if(text[i]<'a'||text[i]>'z')return false;
    }
    FIL file;
#ifdef FEZ_DS_MEDIA
    const char* preference=zoom?"/roms/saves/FEZDSZOM.V1":"/roms/saves/FEZDSLNG.V1";
#else
    const char* preference=zoom?"/roms/saves/FEZZOOM.V1":"/roms/saves/FEZLANG.V1";
#endif
    if(f_open(&file,preference,write?FA_WRITE|FA_OPEN_ALWAYS:FA_READ)!=FR_OK)return false;
    UINT done=0;
    bool ok=f_size(&file)==2||(write&&!f_size(&file));
    if(ok)ok=(write?f_write(&file,data,n,&done):f_read(&file,data,n,&done))==FR_OK&&done==n;
    return f_close(&file)==FR_OK&&ok;
}
bool storage_io(unsigned op,unsigned pos,void *data,unsigned n){
    if(!mounted||!n)return false;
    if(op>=DS_LANG_READ&&op<=DS_ZOOM_WRITE)return preference_io(op,pos,data,n);
    FIL *file=&game;
    unsigned slot=0;
    if(op==DS_LOAD||op==DS_SAVE){
        slot=pos/SaveSize;pos%=SaveSize;
        if(slot>2||!writable[slot]||pos<1024||pos>=7680||n>7680-pos)return false;
        if(op==DS_SAVE&&(n>256||pos%256||n%32))return false;
        if(absent[slot]){
            if(op==DS_LOAD){memset(data,0xff,n);return true;}
            writable[slot]=open_save(slot,true);
            if(!writable[slot])return false;
        }
        file=journal+slot;
    }else if(op!=DS_ROM)return false;
    if(pos>=f_size(file)||n>f_size(file)-pos||f_lseek(file,pos)!=FR_OK)return false;
    UINT done=0;
    if(op!=DS_SAVE)return f_read(file,data,n,&done)==FR_OK&&done==n;
    writable[slot]=f_write(file,data,n,&done)==FR_OK&&done==n&&f_sync(file)==FR_OK;
    return writable[slot];
}
#ifndef FEZ_RETAIL
// ARM7 timer 0 runs at the same rate as the ARM9 frame counter.
// Timers 2 and 3 remain dedicated to music playback.
static unsigned short read_time(void){
#ifdef STORAGE_TEST
    return 0;
#else
    return *(volatile unsigned short*)0x04000100;
#endif
}
#endif
// Called between ordinary requests. Only complete pages are published.
bool storage_music(volatile MusicRequest* job,void* out){
    if(job->state!=MusicReading)return false;
    unsigned pos=job->offset,n=job->bytes;
#ifndef FEZ_RETAIL
    unsigned begin=read_time();
#endif
    UINT done=0;
    bool ok=mounted&&musicOpen&&n&&n<=PageBytes&&!(pos%512)&&!(n%512)&&
        pos<f_size(&music)&&n<=f_size(&music)-pos&&f_lseek(&music,pos)==FR_OK&&
        f_read(&music,out,n,&done)==FR_OK&&done==n;
#ifndef FEZ_RETAIL
    job->ticks=(read_time()-begin)&65535;
#endif
    __asm__ volatile("":::"memory");
    job->state=ok?MusicReady:MusicFailed;
    return true;
}
bool storage_turn(volatile TurnRequest* job,void* out,bool expanded){
    if(job->state!=TurnReading)return false;
    unsigned pos=job->offset,n=job->bytes;
    bool ok=expanded&&turn_span(pos,n)&&storage_io(DS_ROM,pos,out,n);
    __asm__ volatile("":::"memory");
    job->state=ok?TurnReady:TurnFailed;
    return true;
}
#ifndef FEZ_RETAIL
void storage_finish(volatile PerfQueue* queue,unsigned now){
    if(!mounted)return;
    // No new producer after PowerSafe. Drain all five logs, even if a
    // batch was part way through a row. Saves already use f_sync.
#ifndef STORAGE_TEST
    for(unsigned i=0;i<DoorCapacity&&doorStep(DOOR_IPC,now);++i){}
#endif
    queue->flush=1;
    for(unsigned i=0;i<20*(PerfCapacity+1);++i)
        if(!perfStep(queue,now))break;
}
#endif
#ifndef STORAGE_TEST
void storage_start(void){
#ifndef FEZ_RETAIL
    perfStart(PERF_IPC);doorStart(DOOR_IPC);
#endif
    STORAGE->command=0;
    // POWER still uses timer 0 for its bounded reset delay without logging.
    *(volatile unsigned*)0x04000100=0x00830000u;
    MUSIC_REQUEST->state=MusicIdle;
    TURN_REQUEST->state=TurnIdle;
    STORAGE->success=0;
    if(!*(volatile unsigned*)0x04004008)STORAGE->ready=DS_SLOT;
    else STORAGE->ready=storage_open()?DS_READY:DS_FAILED;
}
void storage_tick(unsigned canLog){
    if(!mounted)return;
    if(!STORAGE->command){
        if(storage_music(MUSIC_REQUEST,MUSIC_PAGE))return;
        // Never get ahead of gameplay requests or the audio ring.
        if(canLog&&TURN_REQUEST->state==TurnReading&&
           storage_turn(TURN_REQUEST,TURN_PAGE,(*(volatile unsigned*)0x04004008&0x8000)!=0))return;
#ifndef FEZ_RETAIL
        static bool pending;
        static unsigned short last;
        // One durable event per idle slice. Normal reads, music, and
        // saves take precedence. A log failure disables only this CSV.
        if(canLog&&!DOOR_IPC->error&&DOOR_IPC->tail!=DOOR_IPC->head&&
           (unsigned short)(read_time()-last)>=PerfHz/120){
            doorStep(DOOR_IPC,*(volatile unsigned*)0x023e4040);
            last=read_time();
            return;
        }
        // A slow FAT allocation must not monopolize the same ARM7 loop
        // that services music and reads. Leave at least 8 ms to replenish
        // the ring after a slice. Normal requests never wait for this gate.
        if(mounted&&canLog&&(pending||(!PERF_IPC->error&&
            (PERF_IPC->head!=PERF_IPC->tail||PERF_IPC->flush)))&&
            (unsigned short)(read_time()-last)>=PerfHz/120){
            pending=perfStep(PERF_IPC,*(volatile unsigned*)0x023e4040);
            last=read_time();
        }
#endif
        return;
    }
    unsigned ptr=STORAGE->buffer,len=STORAGE->length;
    STORAGE->success=storage_range(STORAGE->command,ptr,len,*(volatile unsigned*)0x04004008&0x8000)&&
        storage_io(STORAGE->command,STORAGE->offset,(void*)ptr,len);
#ifndef FEZ_RETAIL
    if(!STORAGE->success&&STORAGE->command<=DS_SAVE)++DOOR_IPC->ioErrors;
#endif
    __asm__ volatile("":::"memory");
    STORAGE->command=0;
}
#endif
