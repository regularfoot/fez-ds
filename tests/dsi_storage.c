// Exercise the cartridge and journal on a disposable FAT32 volume in memory.
// No raw devices are opened. The ROM argument is opened read-only.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#include "diskio.h"
#include "../src/dsi/mailbox.h"
static unsigned commits;
#ifdef FEZ_RETAIL
// The mailbox retains its layout. Retail leaves the timing word untouched.
enum { ExpectedTicks=65535 };
static void checkDirectory(const char* path,unsigned expected){
    DIR dir;
    FILINFO info;
    unsigned count=0;
    assert(f_opendir(&dir,path)==FR_OK);
    for(;;){
        assert(f_readdir(&dir,&info)==FR_OK);
        if(!info.fname[0])break;
        assert(!strstr(info.fname,".CSV"));
        ++count;
    }
    assert(f_closedir(&dir)==FR_OK&&count==expected);
}
#else
enum { ExpectedTicks=0 };
#include "../src/dsi/perf.h"
#include "../src/dsi/wake_trace.h"
void perfStart(volatile PerfQueue*);
void storage_finish(volatile PerfQueue*,unsigned);
bool perfStep(volatile PerfQueue*,unsigned);
static unsigned slices;
static void perfTick(volatile PerfQueue* q,unsigned stamp){
    unsigned count=0;
    bool again;
    do{
        unsigned before=commits;
        again=perfStep(q,stamp);
        // No service turn may block on more than one file commit.
        assert(commits-before<=1);
        assert(++count<=16*(PerfCapacity+1));++slices;
    }while(again);
}
#endif

bool storage_open(void);
bool storage_wake(void);
bool storage_music(volatile MusicRequest*,void*);
bool storage_turn(volatile TurnRequest*,void*,bool);
bool storage_io(unsigned,unsigned,void*,unsigned);
enum { sectors=1048576 };
static unsigned char *disk;
static unsigned badReads,wrongHeader,initializations,writesOnBus;
DSTATUS disk_status(BYTE d){return d?STA_NOINIT:0;}
DSTATUS disk_initialize(BYTE d){++initializations;return disk_status(d);}
DRESULT disk_read(BYTE d,BYTE* p,LBA_t a,UINT n){
    assert(!d&&n&&a<sectors&&n<=sectors-a&&!((uintptr_t)p&1));
    if(badReads){--badReads;return RES_ERROR;}
    memcpy(p,disk+512*a,512*n);
    if(wrongHeader)p[12]^=1;
    return RES_OK;
}
DRESULT disk_write(BYTE d,const BYTE* p,LBA_t a,UINT n){
    assert(!d&&n&&a<sectors&&n<=sectors-a&&!((uintptr_t)p&3));
    ++writesOnBus;memcpy(disk+512*a,p,512*n);return RES_OK;
}
DRESULT disk_ioctl(BYTE d,BYTE op,void *out){
    assert(!d);
    switch(op){
        case GET_SECTOR_COUNT:*(LBA_t*)out=sectors;return RES_OK;
        case GET_BLOCK_SIZE:*(DWORD*)out=1;return RES_OK;
        case CTRL_SYNC:++commits;return RES_OK;
        default:return RES_PARERR;
    }
}
#ifdef FEZ_DS_MEDIA
#define CODE "FZDC"
#define LABEL "DS on DSi"
static const char* named="/roms/FEZ-DS.nds";
static const char* other="/roms/FEZ-DSi.nds";
static const char* journals[]={"/roms/saves/FEZDS1.SAV","/roms/saves/FEZDS2.SAV","/roms/saves/FEZDS3.SAV"};
static const char* protectedFiles[]={"/roms/saves/FEZDSI.SAV","/roms/saves/FEZDSI2.SAV","/roms/saves/FEZDSI3.SAV","/roms/saves/FEZ-DS.SAV","/roms/saves/FEZLANG.V1","/roms/saves/FEZZOOM.V1"};
static const char* preference="/roms/saves/FEZDSLNG.V1";
static const char* scaleFile="/roms/saves/FEZDSZOM.V1";
#else
#define CODE "FZDI"
#define LABEL "DSi"
static const char* named="/roms/FEZ-DSi.nds";
static const char* other="/roms/FEZ-DS.nds";
static const char* journals[]={"/roms/saves/FEZDSI.SAV","/roms/saves/FEZDSI2.SAV","/roms/saves/FEZDSI3.SAV"};
static const char* protectedFiles[]={"/roms/saves/FEZDS1.SAV","/roms/saves/FEZDS2.SAV","/roms/saves/FEZDS3.SAV","/roms/saves/FEZ-DSI.SAV","/roms/saves/FEZDSLNG.V1","/roms/saves/FEZDSZOM.V1"};
static const char* preference="/roms/saves/FEZLANG.V1";
static const char* scaleFile="/roms/saves/FEZZOOM.V1";
#endif
int main(int argc,char** argv){
    assert(argc>=2&&argc<=6);
    FILE *source=fopen(argv[1],"rb");assert(source);
    disk=calloc(sectors,512);assert(disk);
    static BYTE bytes[65536],verify[65536],save[8192];
    FATFS fs;FIL file;UINT got=0;
    MKFS_PARM options={.fmt=FM_FAT32|FM_SFD,.au_size=2048};
    assert(f_mkfs("",&options,bytes,sizeof bytes)==FR_OK);
    assert(f_mount(&fs,"",1)==FR_OK);
    assert(f_mkdir("/roms")==FR_OK&&f_mkdir("/roms/saves")==FR_OK);
    for(unsigned i=0;i<sizeof protectedFiles/sizeof *protectedFiles;i++){
        assert(f_open(&file,protectedFiles[i],FA_WRITE|FA_CREATE_NEW)==FR_OK);
        memset(bytes,61+i,8192);
        unsigned len=i>=4?2:8192;
        assert(f_write(&file,bytes,len,&got)==FR_OK&&got==len&&f_close(&file)==FR_OK);
    }
    assert(f_open(&file,"/roms/Fez.nds",FA_WRITE|FA_CREATE_NEW)==FR_OK);
    unsigned total=0;
    for(;;){
        unsigned n=fread(bytes,1,sizeof bytes,source);
        if(!n)break;
        assert(f_write(&file,bytes,n,&got)==FR_OK&&n==got);
        total+=n;
    }
    assert(total>210000000&&f_close(&file)==FR_OK);
    assert(f_mount(NULL,"",0)==FR_OK);
    // Previous installations only have Fez.nds. Rename it on the
    // disposable disk, put decoys at the old and DS paths, then test
    // all ROM, audio, turn and save transfers against the named image.
#ifdef FEZ_DS_MEDIA
    // A DS build must not treat a pre-existing DSi file as its own.
    assert(!storage_open());
#else
    assert(storage_open());
    assert(storage_io(DS_ROM,0,bytes,512)&&bytes[18]==2&&!memcmp(bytes+12,CODE,4));
    MusicRequest legacy={MusicReading,0,512,0};
    assert(storage_music(&legacy,verify)&&!memcmp(bytes,verify,512));
#endif
    assert(f_mount(NULL,"",0)==FR_OK&&f_mount(&fs,"",1)==FR_OK);
    assert(f_rename("/roms/Fez.nds",named)==FR_OK);
    assert(f_stat(named,NULL)==FR_OK);
    assert(f_stat(journals[0],NULL)==FR_NO_FILE);
    for(unsigned i=0;i<2;++i){
        assert(f_open(&file,i?other:"/roms/Fez.nds",FA_WRITE|FA_CREATE_NEW)==FR_OK);
        memset(bytes,0,512);
        memcpy(bytes+12,i&&CODE[3]=='I'?"FZDC":"FZDI",4);
        assert(f_write(&file,bytes,512,&got)==FR_OK&&got==512&&f_close(&file)==FR_OK);
    }
    assert(f_mount(NULL,"",0)==FR_OK&&storage_open());
    assert(storage_io(DS_LOAD,1024,verify,96));
    for(unsigned i=0;i<96;i++)assert(verify[i]==0xff);
    assert(f_stat(journals[0],NULL)==FR_NO_FILE);
    puts(LABEL " SD: named ROM, no foreign fallback, no save on opening the menu OK");
    unsigned remounts=0;
    assert(storage_io(DS_ROM,0,bytes,512)&&bytes[18]==2&&!memcmp(bytes+12,CODE,4));
    MusicRequest page={0};
    assert(!storage_music(&page,verify));
    assert(PageStart+PageBytes==0x023fc000);
    for(unsigned k=1;k<=64;k++){
        unsigned pos=(k*75119u%(total/512-4))*512;
        unsigned n=(1+(k&3))*512;
        page=(MusicRequest){MusicReading,pos,n,65535};
        assert(storage_music(&page,verify)&&page.state==MusicReady&&page.ticks==ExpectedTicks);
        assert(!storage_music(&page,verify));
        assert(storage_io(DS_ROM,0,bytes,512)&&!memcmp(bytes+12,CODE,4));
        assert(!fseek(source,pos,SEEK_SET)&&fread(bytes,1,n,source)==n&&!memcmp(bytes,verify,n));
    }
    for(unsigned k=0;k<4;k++){
        unsigned positions[]={0,512,1,total},lengths[]={0,PageBytes+512,512,512};
        page=(MusicRequest){MusicReading,positions[k],lengths[k],65535};
        memset(verify,0x55,PageBytes);
        assert(storage_music(&page,verify)&&page.state==MusicFailed&&page.ticks==ExpectedTicks);
        for(unsigned j=0;j<PageBytes;++j)assert(verify[j]==0x55);
    }
    puts("ROM music: 64 independent ARM7 page reads and 4 rejected ranges");
    TurnRequest camera={0};
    assert(!storage_turn(&camera,verify,true));
    unsigned synced=commits;
    for(unsigned i=0;i<128;i++){
        unsigned pos=((573691*i+12)%(total/512-16))*512;
        unsigned n=(1+i%16)*512;
        camera=(TurnRequest){TurnReading,pos,n};
        assert(storage_turn(&camera,verify,true)&&camera.state==TurnReady);
        assert(!storage_turn(&camera,verify,true));
        assert(!fseek(source,pos,SEEK_SET)&&fread(bytes,1,n,source)==n&&!memcmp(bytes,verify,n));
        page=(MusicRequest){MusicReading,0,512,0};
        assert(storage_music(&page,verify)&&page.state==MusicReady);
        assert(storage_io(DS_ROM,0,bytes,512)&&!memcmp(bytes,verify,512));
    }
    for(unsigned k=0;k<6;k++){
        unsigned pos[]={0,512,1,total,total-512,0},len[]={0,TurnBytes+512,512,512,1024,512};
        camera=(TurnRequest){TurnReading,pos[k],len[k]};
        memset(verify,0x55,TurnBytes);
        assert(storage_turn(&camera,verify,k!=5)&&camera.state==TurnFailed);
        for(unsigned j=0;j<TurnBytes;j++)assert(verify[j]==0x55);
    }
    assert(commits==synced);
    puts("DSi camera SD: 128 reads interleaved with music, 6 bad ranges or unavailable RAM rejected, no writes");
    assert(!storage_io(DS_ROM,total-1,bytes,512));
    assert(!storage_io(DS_SAVE,0,bytes,256)&&!storage_io(DS_SAVE,7680,bytes,256));
    assert(!storage_io(DS_SAVE,1536,bytes,257));
    memset(save,0xff,sizeof save);
    // Alternate village and campaign slots. Remount after every write sequence.
    for(unsigned round=0;round<4;round++){
        unsigned pos=1024+256*(round&1),base=1536+3072*(round&1);
        memset(save+pos,0x30+round,96);
        assert(storage_io(DS_SAVE,pos,save+pos,96));
        for(unsigned j=0;j<3072;j++)save[base+j]=j+round;
        for(int j=2816;j>=0;j-=256)assert(storage_io(DS_SAVE,base+j,save+base+j,256));
        assert(f_mount(NULL,"",0)==FR_OK&&storage_open()); ++remounts;
        assert(storage_io(DS_LOAD,1024,verify,6656)&&!memcmp(verify,save+1024,6656));
    }
    // A changed language persists independently of all three journals.
    char language[]="ja";
    assert(f_stat(preference,NULL)==FR_NO_FILE);
    assert(!storage_io(DS_LANG_READ,0,verify,2)&&f_stat(preference,NULL)==FR_NO_FILE);
    assert(!storage_io(DS_LANG_WRITE,1,language,2)&&!storage_io(DS_LANG_WRITE,0,language,3));
    assert(!storage_io(DS_LANG_WRITE,0,"??",2)&&f_stat(preference,NULL)==FR_NO_FILE);
    for(unsigned i=0;i<2;i++){
        assert(storage_io(DS_LANG_WRITE,0,language,2));
        assert(f_mount(NULL,"",0)==FR_OK&&storage_open()); ++remounts;
        assert(storage_io(DS_LANG_READ,0,verify,2)&&!memcmp(verify,language,2));
        assert(storage_io(DS_LOAD,1024,verify,6656)&&!memcmp(verify,save+1024,6656));
        memcpy(language,"ru",2);
    }
    puts("Language: 2 remounts, no file on read, 3 rejected writes, journal unchanged");
    assert(!storage_io(DS_ZOOM_READ,0,verify,2)&&f_stat(scaleFile,NULL)==FR_NO_FILE);
    assert(!storage_io(DS_ZOOM_WRITE,1,"Z1",2)&&!storage_io(DS_ZOOM_WRITE,0,"Z2",1));
    assert(!storage_io(DS_ZOOM_WRITE,0,"Z5",2)&&!storage_io(DS_ZOOM_WRITE,0,"ru",2));
    assert(f_stat(scaleFile,NULL)==FR_NO_FILE);
    for(int i=4;i>=0;--i){
        char level[]={'Z',(char)('0'+i)};
        assert(storage_io(DS_ZOOM_WRITE,0,level,2));
        assert(f_mount(NULL,"",0)==FR_OK&&storage_open()); ++remounts;
        assert(storage_io(DS_ZOOM_READ,0,verify,2)&&!memcmp(verify,level,2));
        assert(storage_io(DS_LANG_READ,0,verify,2)&&!memcmp(verify,"ru",2));
        assert(storage_io(DS_LOAD,1024,verify,6656)&&!memcmp(verify,save+1024,6656));
    }
    puts("Zoom: 5 remounts, no file on read, 4 rejected writes, language and journal unchanged");
    // Reading the menu must leave empty profiles absent until first use.
    assert(!storage_io(DS_SAVE,3*8192+1024,save,96));
    for(unsigned id=1;id<=2;id++){
        unsigned base=8192*id;
        assert(storage_io(DS_LOAD,base+1024,verify,6656));
        for(unsigned j=0;j<6656;j++)assert(verify[j]==0xff);
        assert(f_stat(journals[id],NULL)==FR_NO_FILE);
        memset(bytes,0x68+id,256);
        assert(storage_io(DS_SAVE,base+1024,bytes,96));
        assert(storage_io(DS_SAVE,base+4608,bytes,256));
    }
    assert(f_mount(NULL,"",0)==FR_OK&&storage_open()); ++remounts;
    assert(storage_io(DS_LOAD,1024,verify,6656)&&!memcmp(verify,save+1024,6656));
    for(unsigned id=1;id<=2;id++){
        assert(storage_io(DS_LOAD,id*8192+1024,verify,6656));
        for(unsigned j=0;j<6656;j++)
            assert(verify[j]==((j<96||(j>=3584&&j<3840))?0x68+id:0xff));
    }
#ifdef FEZ_RETAIL
    // Replace both diagnostic sessions with read-only cold opens and wake probes.
    unsigned prior=writesOnBus;
    for(unsigned session=0;session<2;++session){
        assert(f_mount(NULL,"",0)==FR_OK&&storage_open()); ++remounts;
        assert(storage_wake());
        assert(storage_io(DS_LANG_READ,0,verify,2)&&!memcmp(verify,"ru",2));
        assert(storage_io(DS_ZOOM_READ,0,verify,2)&&!memcmp(verify,"Z0",2));
        assert(writesOnBus==prior);
    }
#else
    // Exercise the real FatFs writer in RAM, not the user's SD card.
    PerfQueue q={0};
    perfStart(&q);
    perfTick(&q,10);
    assert(f_stat("/roms/FEZPERF.CSV",NULL)==FR_NO_FILE);
    assert(f_stat("/roms/FEZGAPS.CSV",NULL)==FR_NO_FILE);
    assert(f_stat("/roms/FEZAUDIO.CSV",NULL)==FR_NO_FILE);
    assert(f_stat("/roms/FEZFRAME.CSV",NULL)==FR_NO_FILE);
    assert(f_stat("/roms/FEZLENS.CSV",NULL)==FR_NO_FILE);
    DoorQueue events={0};doorStart(&events);
    assert(!doorStep(&events,20)&&f_stat("/roms/FEZDOOR.CSV",NULL)==FR_NO_FILE);
    // Hardware9 produced a burst of all-zero door rows on wake.
    // Reject invalid stage/counter combinations before opening a file.
    for(unsigned k=0;k<4;k++){
        DoorQueue bad={0};
        bad.head=k==2?DoorCapacity+1:k==3?~0u:1;
        bad.rows[0].stage=k==0?0:k==1?DoorStopped+1:DoorBegin;
        for(unsigned i=0;i<1700;i++)assert(!doorStep(&bad,20));
        assert(bad.error==2&&!bad.tail&&f_stat("/roms/FEZDOOR.CSV",NULL)==FR_NO_FILE);
    }
    for(unsigned k=1;k<=4;k++){
        events.rows[events.head++]=(DoorSample){3,9,0,k,k<3?3:9,0,k*30,k==4?165:164};
        assert(doorStep(&events,20+k)&&events.tail==k&&!events.error);
    }
    assert(!doorStep(&events,25));
    {
        FIL log;UINT n;
        char buf[512]={0};
        assert(f_open(&log,"/roms/FEZDOOR.CSV",FA_READ)==FR_OK);
        assert(f_read(&log,buf,sizeof buf-1,&n)==FR_OK&&n<sizeof buf-1&&f_close(&log)==FR_OK);
        assert(strstr(buf,",3,9,0,1,3,30,164,0,0,0\r\n"));
        assert(strstr(buf,",3,9,0,4,9,120,165,0,0,0\r\n"));
    }
    for(unsigned i=0;i<11;i++){
        q.rows[q.head++%PerfCapacity]=(PerfSample){3,2,PerfLook,25,PerfHz,3273,3,14,9,1};
        if(i==2)q.rows[(q.head-1)%PerfCapacity]=(PerfSample){3,2,PerfTurn,27,14769,547,0,0,10,1,
            {26,14222,0,0,547,0,155,220,172,3,7,9}};
        if(i==1)q.rows[(q.head-1)%PerfCapacity].lens=(PerfLens){25,0,9,2,1,544,494,584,61235,-181};
        if(i==1)q.rows[(q.head-1)%PerfCapacity].gaps=(PerfGaps){3,4923,2,3,2188,0,240,1528,420,21,440,31};
        q.rows[(q.head-1)%PerfCapacity].audio=(PerfAudio){24,i==1,3,4,12,0,68,4,0,7};
        perfTick(&q,10+i);
        assert(!q.error&&q.tail==q.head);
    }
    // Hardware POWER may arrive between the last sample and its flush.
    // Wait for filesystem synchronization before acknowledging the exit.
    storage_finish(&q,22);
    assert(!q.flush&&!q.error);
    assert(f_mount(NULL,"",0)==FR_OK&&storage_open()); ++remounts;
    perfStart(&q);
    assert(f_stat("/roms/FEZGAPS.CSV",NULL)==FR_NO_FILE);
    q.rows[q.head++]=(PerfSample){24,3,PerfPlay,60,PerfHz,655,0,50,5,0,
        {3,4923,2,3,2188,1,240,600,1348,3,27,12},{20,0,1,4,16,1,219,3,1,911}};
    // Force an audio read and a normal ROM request between every
    // phase of a first sample with four previously inactive logs.
    unsigned before=commits,turns=0;
    for(;;){
        unsigned prior=commits;
        bool more=perfStep(&q,99);
        assert(commits-prior<=1&&turns++<20);
        if(turns<5)assert(q.tail==0);
        if(!more)break;
        MusicRequest request={MusicReading,0,512,0};
        unsigned char page[512] __attribute__((aligned(4)));
        assert(storage_music(&request,page)&&request.state==MusicReady);
        assert(storage_io(DS_ROM,0,verify,512)&&!memcmp(page,verify,512));
    }
    assert(q.tail==q.head&&turns>=13&&commits-before==4);
    printf("FAT logging: four commits across %u turns, %u interleaved audio and ROM pairs OK\n",turns,turns-1);
    assert(!q.error);
    assert(f_mount(NULL,"",0)==FR_OK&&storage_open()); ++remounts;
    assert(f_open(&file,"/roms/FEZPERF.CSV",FA_READ)==FR_OK);
    assert(f_read(&file,bytes,sizeof bytes-1,&got)==FR_OK&&got&&got<sizeof bytes-1);
    bytes[got]=0;
    assert(f_close(&file)==FR_OK);
    char *log=(char*)bytes;
    assert(!strncmp(log,"session_s,",10));
    assert(strstr(log,"10,3,3,2,5,451,27,598,17,0,0,10,1,0\r\n"));
    assert(strstr(log,"10,11,3,2,1,1000,25,250,100,3,14,9,1,0\r\n"));
    assert(strstr(log,"99,1,24,3,0,1000,60,600,20,0,50,5,0,0\r\n"));
    int lines=0;
    while(*log)if(*log++=='\n')++lines;
    assert(lines==13);
    if(argc>=3){
        FILE *example=fopen(argv[2],"wbx");assert(example);
        assert(fwrite(bytes,1,got,example)==got);
        assert(!fclose(example));
    }
    assert(f_open(&file,"/roms/FEZGAPS.CSV",FA_READ)==FR_OK);
    assert(f_read(&file,bytes,sizeof bytes-1,&got)==FR_OK&&got&&got<sizeof bytes-1);
    bytes[got]=0;
    assert(f_close(&file)==FR_OK);
    assert(strstr((char*)bytes,"99,1,24,3,3,4923,2,3,2188,1,240,600,1348\r\n"));
    if(argc>=4){
        FILE *example=fopen(argv[3],"wbx");assert(example);
        assert(fwrite(bytes,1,got,example)==got);
        assert(!fclose(example));
    }
    assert(f_open(&file,"/roms/FEZAUDIO.CSV",FA_READ)==FR_OK);
    assert(f_read(&file,bytes,sizeof bytes-1,&got)==FR_OK&&got&&got<sizeof bytes-1);
    bytes[got]=0;
    assert(f_close(&file)==FR_OK);
    assert(strstr((char*)bytes,"10,2,3,2,1,24,1,3,4,12,0,68,4,0,7\r\n"));
    assert(strstr((char*)bytes,"99,1,24,3,0,20,0,1,4,16,1,219,3,1,911\r\n"));
    if(argc>=5){
        FILE *example=fopen(argv[4],"wbx");assert(example);
        assert(fwrite(bytes,1,got,example)==got);
        assert(!fclose(example));
    }
    assert(f_open(&file,"/roms/FEZLENS.CSV",FA_READ)==FR_OK);
    assert(f_read(&file,bytes,sizeof bytes-1,&got)==FR_OK&&got&&got<sizeof bytes-1);
    bytes[got]=0;
    assert(f_close(&file)==FR_OK);
    assert(strstr((char*)bytes,"10,2,3,2,25,0,9,2,1,544,494,584,61235,-181\r\n"));
    assert(f_open(&file,"/roms/FEZFRAME.CSV",FA_READ)==FR_OK);
    assert(f_read(&file,bytes,sizeof bytes-1,&got)==FR_OK&&got&&got<sizeof bytes-1);
    bytes[got]=0;
    assert(f_close(&file)==FR_OK);
    assert(strstr((char*)bytes,"10,3,3,2,5,26,14222,0,0,547,0,155,373,3,7,9\r\n"));
    assert(strstr((char*)bytes,"10,2,3,2,1,3,4923,2,3,2188,0,240,1456,21,440,31\r\n"));
    assert(strstr((char*)bytes,"99,1,24,3,0,3,4923,2,3,2188,1,240,1906,3,27,12\r\n"));
    if(argc==6){
        FILE *example=fopen(argv[5],"wbx");assert(example);
        assert(fwrite(bytes,1,got,example)==got);
        assert(!fclose(example));
    }
    assert(f_open(&file,"/roms/FEZFRAME.CSV",FA_WRITE|FA_CREATE_ALWAYS)==FR_OK);
    assert(f_write(&file,"keep",4,&got)==FR_OK&&got==4&&f_close(&file)==FR_OK);
    perfStart(&q);q.head=1;perfTick(&q,100);
    assert(q.frameError&&!q.audioError&&!q.gapError&&!q.error&&q.tail==q.head);
    assert(f_open(&file,"/roms/FEZFRAME.CSV",FA_READ)==FR_OK);
    assert(f_read(&file,bytes,8,&got)==FR_OK&&got==4&&!memcmp(bytes,"keep",4));
    assert(f_close(&file)==FR_OK);
    puts("FEZFRAME: world and head turns, walking, separate failure and unrelated file preserved");
    assert(f_open(&file,"/roms/FEZAUDIO.CSV",FA_WRITE|FA_CREATE_ALWAYS)==FR_OK);
    assert(f_write(&file,"keep",4,&got)==FR_OK&&got==4&&f_close(&file)==FR_OK);
    perfStart(&q);q.head=1;perfTick(&q,100);
    assert(q.audioError&&!q.gapError&&!q.error&&q.tail==q.head);
    assert(f_open(&file,"/roms/FEZAUDIO.CSV",FA_READ)==FR_OK);
    assert(f_read(&file,bytes,16,&got)==FR_OK&&got==4&&!memcmp(bytes,"keep",4));
    assert(f_close(&file)==FR_OK);
    puts("FEZAUDIO: opt-in, two sessions, separate failure and unrelated file preserved");
    assert(f_open(&file,"/roms/FEZGAPS.CSV",FA_WRITE|FA_CREATE_ALWAYS)==FR_OK);
    assert(f_write(&file,"other",5,&got)==FR_OK&&got==5&&f_close(&file)==FR_OK);
    perfStart(&q);q.head=1;perfTick(&q,100);
    assert(q.gapError&&!q.error&&q.tail==q.head);
    assert(f_open(&file,"/roms/FEZGAPS.CSV",FA_READ)==FR_OK);
    assert(f_read(&file,bytes,16,&got)==FR_OK&&got==5&&!memcmp(bytes,"other",5));
    assert(f_close(&file)==FR_OK);
    puts("FEZGAPS: opt-in, motion record, separate failure and unrelated file preserved");
#ifdef FEZ_WAKE_DIAG
    {
        const char* path="/roms/FEZWAKE.CSV";
        unsigned values[WakeColumns]={123,9,0,1,WakePark,2,1};
        // Only this disposable FAT image is modified. An unrelated file
        // must never turn into a diagnostic stream.
        assert(f_open(&file,path,FA_CREATE_NEW|FA_WRITE)==FR_OK);
        assert(f_write(&file,"unrelated\n",10,&got)==FR_OK&&got==10&&f_close(&file)==FR_OK);
        unsigned prior=writesOnBus;
        assert(!wakeRecord(values)&&writesOnBus==prior);
        assert(f_open(&file,path,FA_READ)==FR_OK);
        assert(f_read(&file,bytes,16,&got)==FR_OK&&got==10&&!memcmp(bytes,"unrelated\n",10));
        assert(f_close(&file)==FR_OK&&f_rename(path,"/roms/OTHER.CSV")==FR_OK);
        unsigned flushes=commits;
        for(unsigned stage=WakePark;stage<=WakeContinue;++stage){
            values[4]=stage;
            assert(wakeRecord(values)&&commits>flushes);
            flushes=commits;
            assert(f_open(&file,path,FA_READ)==FR_OK);
            char content[1024]={0};
            assert(f_read(&file,content,sizeof content-1,&got)==FR_OK&&f_close(&file)==FR_OK);
            assert(got>100&&content[got-1]=='\n'&&!strncmp(content,"rtc,ver,rom,cycle,event,",24));
            unsigned rows=0;for(unsigned i=0;i<got;i++)rows+=content[i]=='\n';
            assert(rows==stage+1);
        }
        puts("Wake markers: four independent durable events and unrelated file preserved OK");
    }
#endif
    // A name collision must stop the logger and leave all journals live.
    assert(f_open(&file,"/roms/FEZPERF.CSV",FA_WRITE|FA_CREATE_ALWAYS)==FR_OK);
    assert(f_write(&file,"another file",12,&got)==FR_OK&&got==12&&f_close(&file)==FR_OK);
    perfStart(&q);q.head=1;perfTick(&q,100);assert(q.error);
    assert(f_open(&file,"/roms/FEZPERF.CSV",FA_READ)==FR_OK);
    assert(f_read(&file,bytes,64,&got)==FR_OK&&got==12&&!memcmp(bytes,"another file",12));
    assert(f_close(&file)==FR_OK);
#endif
    assert(storage_io(DS_LOAD,1024,verify,6656)&&!memcmp(verify,save+1024,6656));
    for(unsigned id=1;id<=2;id++){
        assert(storage_io(DS_LOAD,id*8192+1024,verify,6656));
        for(unsigned j=0;j<6656;j++)
            assert(verify[j]==((j<96||(j>=3584&&j<3840))?0x68+id:0xff));
    }
#ifndef FEZ_RETAIL
    puts("Performance CSV: two sessions, 12 samples, forced flush, existing file protected, all saves intact");
#endif
    // Probe on wake must never open, create, flush or retry a save.
    unsigned writes=writesOnBus,init=initializations;
    assert(storage_wake()&&initializations==init&&writesOnBus==writes);
    badReads=1;
    assert(storage_wake()&&initializations==init+1&&!badReads&&writesOnBus==writes);
    page=(MusicRequest){MusicReading,512,512,0};
    assert(storage_music(&page,verify)&&page.state==MusicReady);
    assert(!fseek(source,512,SEEK_SET)&&fread(bytes,1,512,source)==512&&!memcmp(bytes,verify,512));
    assert(storage_io(DS_LOAD,1024,verify,6656)&&!memcmp(verify,save+1024,6656));
    assert(writesOnBus==writes);
    // Backward seeks cross cluster boundaries, like texture paging and sound effects.
    for(unsigned pos=total;pos;){
        unsigned n=pos>sizeof bytes?sizeof bytes:pos;
        pos-=n;
        assert(!fseek(source,pos,SEEK_SET)&&fread(bytes,1,n,source)==n);
        assert(storage_io(DS_ROM,pos,verify,n)&&!memcmp(bytes,verify,n));
    }
    wrongHeader=1;
    assert(!storage_wake()&&!storage_io(DS_SAVE,1024,save,96)&&writesOnBus==writes);
    wrongHeader=0;
    assert(f_mount(NULL,"",0)==FR_OK&&storage_open());
    badReads=2;
    assert(!storage_wake()&&!badReads&&!storage_io(DS_SAVE,1024,save,96)&&writesOnBus==writes);
    puts("Wake: direct read, transient recovery, music resume, foreign media and persistent error, zero writes OK");
    assert(f_mount(NULL,"",0)==FR_OK);
    assert(f_mount(&fs,"",1)==FR_OK);
#ifdef FEZ_RETAIL
    checkDirectory("/",1);
    checkDirectory("/roms",4); // Named ROM, two decoys, saves directory.
    checkDirectory("/roms/saves",11); // Three journals, two preferences, six protected files.
    puts("Retail FAT32: two read-only reopens, untouched music timing, no CSV or extra files");
#endif
    for(unsigned i=0;i<sizeof protectedFiles/sizeof *protectedFiles;i++){
        assert(f_open(&file,protectedFiles[i],FA_READ)==FR_OK);
        unsigned len=i>=4?2:8192;
        assert(f_read(&file,verify,sizeof verify,&got)==FR_OK&&got==len);
        for(unsigned j=0;j<len;j++)assert(verify[j]==61+i);
        assert(f_close(&file)==FR_OK);
    }
    assert(f_mount(NULL,"",0)==FR_OK);
    puts(LABEL " SD: 6 foreign profiles and preferences byte-identical");
    extern const char *launchCommand;
    extern unsigned launchLength;
    launchCommand=other;launchLength=strlen(other)+1;
    assert(!storage_open()); // Wrong game code, even with a valid default ROM.
    launchCommand="sd:/missing.nds";launchLength=strlen(launchCommand)+1;
    assert(!storage_open());
    --launchLength;
    assert(storage_open()); // Incomplete loader argument falls back to default.
    assert(f_mount(NULL,"",0)==FR_OK&&f_mount(&fs,"",1)==FR_OK);
    static const char args[]="sd:/Nintendo DS/Игры/F/FEZ.nds\0second";
    assert(f_mkdir("/Nintendo DS")==FR_OK&&f_mkdir("/Nintendo DS/Игры")==FR_OK);
    assert(f_mkdir("/Nintendo DS/Игры/F")==FR_OK&&f_rename(named,args+3)==FR_OK);
    assert(f_mount(NULL,"",0)==FR_OK);
    launchCommand=args;launchLength=sizeof args;
    writes=writesOnBus;
    assert(storage_open()&&storage_io(DS_ROM,0,bytes,512)&&!memcmp(bytes+12,CODE,4));
    MusicRequest relocated={MusicReading,0,512,0};
    assert(storage_music(&relocated,verify)&&!memcmp(bytes,verify,512));
    assert(storage_io(DS_LOAD,1024,verify,6656)&&!memcmp(verify,save+1024,6656));
    assert(writes==writesOnBus&&f_mount(NULL,"",0)==FR_OK);
    puts(LABEL " SD: nested UTF-8 ROM, music, original save, missing and foreign paths OK");
    fclose(source);free(disk);
    assert(remounts==14);
    printf(LABEL " FAT32: %u ROM bytes compared, %u remounts, 3 independent profiles intact\n",total,remounts);
}
