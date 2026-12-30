// ARM7 only. Keep the SD file and all conversion work off the render path.
#ifndef FEZ_RETAIL
#include "ff.h"
#include "perf.h"
#include <stdbool.h>
#include <string.h>
enum { Limit=4*1024*1024, Batch=8 };
static const char header[]="session_s,sample,level,side,mode,ms,frames,fps10,max_ms,over50,moving,turning,audio_gaps,dropped\r\n";
static const char gapHeader[]="session_s,sample,level,side,intervals,ticks,late,missed_lcd,max_ticks,airborne,update_ticks,draw_ticks,wait_ticks\r\n";
static const char frameHeader[]="session_s,sample,level,side,mode,intervals,ticks,late,missed_lcd,max_ticks,airborne,update_ticks,render_ticks,lower_ticks,lcd_ticks,gpu_ticks\r\n";
static const char lensHeader[]="session_s,sample,level,side,reads,min_lines,low_lines,underflows,ram_overflows,eye_x16,eye_y16,eye_z16,yaw,pitch\r\n";
static const char audioHeader[]="session_s,sample,level,side,mode,blocks,underruns,demand_reads,prefetch_reads,hits,read_errors,worst_ticks,background,failed,read_ticks\r\n";
typedef struct {
    FIL file;
    char text[1024];
    unsigned used;
    bool opened,dirty;
} Log;
static Log rates,gaps,sound,detail,lens;
static unsigned lines,session,serial,stage;
enum { MainRow, MotionRow, FrameRow, LensRow, SoundRow,
       RatesOut, MotionOut, SoundOut, FrameOut, LensOut, Finished };

void perfStart(volatile PerfQueue* q){
    q->tail=q->head=q->flush=q->lost=q->error=q->gapError=q->audioError=q->frameError=q->lensError=0;
    rates.used=gaps.used=sound.used=detail.used=lens.used=lines=session=serial=0;
    stage=MainRow;
    rates.opened=gaps.opened=sound.opened=detail.opened=lens.opened=false;
    rates.dirty=gaps.dirty=sound.dirty=detail.dirty=lens.dirty=false;
}
static bool openLog(Log* log,const char* path,const char* expected,unsigned length){
    if(log->opened)return true;
    if(f_open(&log->file,path,FA_OPEN_ALWAYS|FA_READ|FA_WRITE)!=FR_OK)return false;
    FSIZE_t size=f_size(&log->file);
    if(!size){
        memcpy(log->text,expected,length);
        log->used=length;
    }else{
        // Never overwrite an unrelated file or append to a torn row.
        char check[160],last;
        UINT n;
        if(length>sizeof check||size<length||size>=Limit||
           f_read(&log->file,check,length,&n)!=FR_OK||n!=length||
           memcmp(check,expected,length)||f_lseek(&log->file,size-1)!=FR_OK||
           f_read(&log->file,&last,1,&n)!=FR_OK||n!=1||last!='\n'){
            f_close(&log->file);
            return false;
        }
    }
    log->opened=true;
    return true;
}
static void number(Log* log,unsigned x,char sep){
    char num[10];unsigned n=0;
    do{num[n++]='0'+x%10;x/=10;}while(x);
    while(n)log->text[log->used++]=num[--n];
    log->text[log->used++]=sep;
}
static bool writeBatch(Log* log){
    if(!log->used)return true;
    UINT n;
    if(!log->opened||f_size(&log->file)>Limit-log->used||
       f_write(&log->file,log->text,log->used,&n)!=FR_OK||n!=log->used)return false;
    log->dirty=true;
    log->used=0;
    return true;
}
#ifdef FEZ_WAKE_DIAG
#include "wake_trace.h"
// Rare, individually synced milestones only. Never reuse the profile,
// door or performance handles. A failed trace disables just this log.
int wakeRecord(const unsigned values[WakeColumns]){
    static Log wake;
    static const char header[]="rtc,ver,rom,cycle,event,a7,a9,wait,e7,e9,edge,park,ack,light,io,cmd,play,blocks,gaps,lcd7,lcd9,ie,irq,aux,aux_return,ie2,extra,sleeps,wakes\r\n";
    if(!openLog(&wake,"/roms/FEZWAKE.CSV",header,sizeof header-1))return 0;
    for(unsigned i=0;i<WakeColumns;i++)number(&wake,values[i],i+1==WakeColumns?'\r':',');
    wake.text[wake.used++]='\n';
    return writeBatch(&wake)&&f_sync(&wake.file)==FR_OK;
}
#endif
// Doorway events are infrequent and survive a hard reset. Do not mix
// these rows with performance batches or any game's journal.
static Log doors;
void doorStart(volatile DoorQueue* q){
    doors.opened=doors.dirty=false;doors.used=0;
    q->tail=q->head=q->error=q->ioErrors=q->spiErrors=0;
}
int doorStep(volatile DoorQueue* q,unsigned clock){
    static const char columns[]="session_s,build,from,to,side,stage,room,game_ticks,serial,flags,io_errors,spi_errors\r\n";
    unsigned tail=q->tail,pending=q->head-tail;
    if(!pending||q->error)return 0;
    const volatile DoorSample* row=&q->rows[tail%DoorCapacity];
    // An impossible counter or unpublished slot must never turn into
    // a stream of blank f_sync calls. Only disable this one log.
    if(pending>DoorCapacity||row->stage<DoorBegin||row->stage>DoorStopped){
        q->error=2;return 0;
    }
    if(!openLog(&doors,"/roms/FEZDOOR.CSV",columns,sizeof columns-1)){
        q->error=1;return 0;
    }
    number(&doors,clock,',');
#ifdef FEZ_DS_MEDIA
    number(&doors,0,',');
#else
    number(&doors,1,',');
#endif
    number(&doors,row->from,',');number(&doors,row->to,',');
    number(&doors,row->side,',');number(&doors,row->stage,',');
    number(&doors,row->room,',');number(&doors,row->ticks,',');
    number(&doors,row->serial,',');number(&doors,row->flags,',');
    number(&doors,q->ioErrors,',');number(&doors,q->spiErrors,'\r');
    doors.text[doors.used++]='\n';
    if(!writeBatch(&doors)||f_sync(&doors.file)!=FR_OK){q->error=1;return 0;}
    ++q->tail;
    return 1;
}
static void prefix(Log* log,const volatile PerfSample* s){
    number(log,session,',');number(log,serial,',');number(log,s->level,',');number(log,s->side,',');
}
static bool motion(const volatile PerfSample* s){
    const volatile PerfGaps* p=&s->gaps;
    if(!p->pairs)return true;
    if(s->mode!=PerfPlay||p->pairs>s->frames||!p->ticks||p->ticks>s->ticks||
       p->late>p->pairs||p->worst>65535||
       !openLog(&gaps,"/roms/FEZGAPS.CSV",gapHeader,sizeof gapHeader-1)||
       (gaps.used>sizeof gaps.text-160&&!writeBatch(&gaps)))return false;
    prefix(&gaps,s);
    number(&gaps,p->pairs,',');number(&gaps,p->ticks,',');
    number(&gaps,p->late,',');number(&gaps,p->missed,',');
    number(&gaps,p->worst,',');number(&gaps,p->air,',');
    number(&gaps,p->update,',');number(&gaps,p->draw,',');number(&gaps,p->wait,'\r');
    gaps.text[gaps.used++]='\n';
    return true;
}
// Do not change the layout or meaning of existing walking logs. The
// extra file includes head and world turns and divides the longest *same* frame
// into five exclusive intervals. Draw includes uploads outside LCD waits.
static bool frame(const volatile PerfSample* s){
    const volatile PerfGaps* p=&s->gaps;
    if(!p->pairs)return true;
    if((s->mode>PerfLook&&s->mode!=PerfTurn)||p->pairs>s->frames||!p->ticks||p->ticks>s->ticks||
       p->late>p->pairs||p->worst>65535||p->worst>p->ticks||
       p->update>p->worst||p->draw>p->worst||p->wait>p->worst||
       p->draw+p->wait+p->update!=p->worst||
       p->lower>p->draw||p->lcd>p->worst||p->gpu>p->worst||
       p->lower+p->lcd+p->gpu>p->draw+p->wait||
       !openLog(&detail,"/roms/FEZFRAME.CSV",frameHeader,sizeof frameHeader-1)||
       (detail.used>sizeof detail.text-192&&!writeBatch(&detail)))return false;
    prefix(&detail,s);
    number(&detail,s->mode,',');number(&detail,p->pairs,',');number(&detail,p->ticks,',');
    number(&detail,p->late,',');number(&detail,p->missed,',');number(&detail,p->worst,',');
    number(&detail,p->air,',');number(&detail,p->update,',');
    number(&detail,p->draw+p->wait-p->lower-p->lcd-p->gpu,',');
    number(&detail,p->lower,',');number(&detail,p->lcd,',');number(&detail,p->gpu,'\r');
    detail.text[detail.used++]='\n';
    return true;
}
static bool audio(const volatile PerfSample* s){
    const volatile PerfAudio* p=&s->audio;
    if(!(p->blocks|p->gaps|p->demand|p->prefetch|p->errors|p->completed))return true;
    if(p->hits>p->blocks||p->failed>p->completed||p->worstRead>65535||p->worst>65535||
       !openLog(&sound,"/roms/FEZAUDIO.CSV",audioHeader,sizeof audioHeader-1)||
       (sound.used>sizeof sound.text-176&&!writeBatch(&sound)))return false;
    prefix(&sound,s);
    number(&sound,s->mode,',');number(&sound,p->blocks,',');number(&sound,p->gaps,',');
    number(&sound,p->demand,',');number(&sound,p->prefetch,',');number(&sound,p->hits,',');
    number(&sound,p->errors,',');number(&sound,p->worst,',');
    number(&sound,p->completed,',');number(&sound,p->failed,',');number(&sound,p->worstRead,'\r');
    sound.text[sound.used++]='\n';
    return true;
}
static void coordinate(int value,char sep){
    if(value<0)lens.text[lens.used++]='-';
    number(&lens,value<0?0u-(unsigned)value:(unsigned)value,sep);
}
static bool glasses(const volatile PerfSample* s){
    const volatile PerfLens* p=&s->lens;
    if(!p->reads)return true;
    if(s->mode!=PerfLook||p->minimum>63||p->low>p->reads||
       p->underflows>p->reads||p->overflow>p->reads||
       !openLog(&lens,"/roms/FEZLENS.CSV",lensHeader,sizeof lensHeader-1)||
       (lens.used>sizeof lens.text-192&&!writeBatch(&lens)))return false;
    prefix(&lens,s);
    number(&lens,p->reads,',');number(&lens,p->minimum,',');number(&lens,p->low,',');
    number(&lens,p->underflows,',');number(&lens,p->overflow,',');
    coordinate(p->x,',');coordinate(p->y,',');coordinate(p->z,',');
    coordinate(p->yaw,',');coordinate(p->pitch,'\r');
    lens.text[lens.used++]='\n';
    return true;
}
// A single first sample used to open, allocate and synchronize several
// FAT files consecutively. Yield to input, music and the ROM service after
// each file and between its data write and its directory commit. The sample
// remains owned by ARM7 until the final reader has finished formatting it.
static bool commit(Log* log,volatile unsigned* error){
    if(*error)return true;
    if(log->used){
        if(!writeBatch(log)){*error=1;return true;}
        return false;
    }
    if(log->dirty){
        if(f_sync(&log->file)!=FR_OK)*error=1;
        log->dirty=false;
    }
    return true;
}
bool perfStep(volatile PerfQueue* q,unsigned clock){
    if(q->error&&stage<RatesOut)return false;
    const volatile PerfSample* s=&q->rows[q->tail%PerfCapacity];
    if(stage==MainRow&&q->head==q->tail){
        if(!q->flush)return false;
        stage=RatesOut;
    }
    switch(stage){
    case MainRow:
        if(!s->ticks||s->ticks>3*PerfHz||s->frames>512||s->worst>65535||
           !openLog(&rates,"/roms/FEZPERF.CSV",header,sizeof header-1)||
           (rates.used>sizeof rates.text-160&&!writeBatch(&rates))){
            q->error=1;return false;
        }
        if(!serial)session=clock;
        ++serial;
        prefix(&rates,s);
        number(&rates,s->mode,',');number(&rates,(s->ticks*1000+PerfHz/2)/PerfHz,',');
        number(&rates,s->frames,',');number(&rates,(s->frames*10*PerfHz+s->ticks/2)/s->ticks,',');
        number(&rates,(s->worst*1000+PerfHz/2)/PerfHz,',');number(&rates,s->slow,',');
        number(&rates,s->moving,',');number(&rates,s->turning,',');number(&rates,s->underruns,',');
        number(&rates,q->lost,'\r');rates.text[rates.used++]='\n';
        break;
    case MotionRow:
        if(!q->gapError&&s->mode==PerfPlay&&!motion(s))q->gapError=1;
        break;
    case FrameRow:
        if(!q->frameError&&!frame(s))q->frameError=1;
        break;
    case LensRow:
        if(!q->lensError&&!glasses(s))q->lensError=1;
        break;
    case SoundRow:
        if(!q->audioError&&!audio(s))q->audioError=1;
        q->tail++;
        ++lines;
        if(lines<Batch&&((serial>1&&!q->flush)||q->tail!=q->head)){
            stage=MainRow;
            return q->tail!=q->head||q->flush;
        }
        break;
    case RatesOut:if(!commit(&rates,&q->error))return true;break;
    case MotionOut:if(!commit(&gaps,&q->gapError))return true;break;
    case SoundOut:if(!commit(&sound,&q->audioError))return true;break;
    case FrameOut:if(!commit(&detail,&q->frameError))return true;break;
    case LensOut:if(!commit(&lens,&q->lensError))return true;break;
    }
    if(++stage!=Finished)return true;
    stage=MainRow;lines=0;
    if(q->tail==q->head)q->flush=0;
    return !q->error&&(q->tail!=q->head||q->flush);
}
#endif
