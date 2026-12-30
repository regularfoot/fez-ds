#include "ff.h"
#include "diskio.h"
#include "sdmmc.h"
static DSTATUS status=STA_NOINIT;
DSTATUS disk_status(BYTE drive){return drive?STA_NOINIT:status;}
DSTATUS disk_initialize(BYTE drive){
    if(drive)return STA_NOINIT;
    sdmmc_controller_init(true);
    status=sdmmc_sdcard_init()?STA_NOINIT:0;
    return status;
}
DRESULT disk_read(BYTE drive,BYTE *dst,LBA_t at,UINT n){
    if(disk_status(drive))return RES_NOTRDY;
    if((uintptr_t)dst&1)return RES_PARERR;
    return sdmmc_sdcard_readsectors(at,n,dst)?RES_ERROR:RES_OK;
}
DRESULT disk_write(BYTE drive,const BYTE *src,LBA_t at,UINT n){
    if(disk_status(drive))return RES_NOTRDY;
    if((uintptr_t)src&3)return RES_PARERR;
    return sdmmc_sdcard_writesectors(at,n,(void*)src)?RES_ERROR:RES_OK;
}
DRESULT disk_ioctl(BYTE drive,BYTE cmd,void *out){
    (void)out;
    return !disk_status(drive)&&cmd==CTRL_SYNC?RES_OK:RES_PARERR;
}
