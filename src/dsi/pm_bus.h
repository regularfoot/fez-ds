#pragma once
// The TWL power manager uses a slower inter-byte cadence and a separate
// stop condition. Bound each busy wait, including recovery after a NACK.
#ifndef FEZ_PM_TEST
#define PM_REG8(a) (*(volatile unsigned char*)(a))
static unsigned pmStatus(void){return PM_REG8(0x04004501);}
static unsigned pmRead(void){return PM_REG8(0x04004500);}
static void pmData(unsigned value){PM_REG8(0x04004500)=value;}
static void pmCommand(unsigned command){PM_REG8(0x04004501)=command;}
static void pmPause(void){
    register unsigned delay __asm__("r0")=0x180;
    __asm__ volatile("swi 0x030000":"+r"(delay)::"r1","r2","r3","r12","lr","cc","memory");
}
#undef PM_REG8
#endif
static int pmIdle(void){
    for(unsigned n=0;n<8192;++n)if(!(pmStatus()&128))return 1;
    return 0;
}
static int pmSelect(unsigned value,unsigned op){
    pmData(value);
    pmCommand(op);
    if(!pmIdle()||!(pmStatus()&16))return 0;
    pmPause();
    return 1;
}
static int transferPM(unsigned reg,int data){
    for(unsigned i=0;i<8;i++){
        if(!pmIdle())return -1;
        if(!pmSelect(0x4a,0xc2)||!pmSelect(reg,0xc0)||
           (data<0&&!pmSelect(0x4b,0xc2))){
            if(!pmIdle())return -1;
            pmCommand(0xc5);
            continue;
        }
        if(data>=0)pmData((unsigned)data);
        pmCommand(data<0?0xe0:0xc0);
        if(!pmIdle())return -1;
        pmPause();
        pmCommand(0xc5);
        if(!pmIdle())return -1;
        if(data<0)return (int)pmRead();
        if(pmStatus()&16)return 0;
    }
    return -1;
}
static int pmReboot(void){
    return transferPM(0x70,1)==0&&transferPM(0x11,1)==0;
}
