#pragma once
// The console stores local calendar fields, including a two-digit year.
// Only differences between readings are used by the four tower hands.
#define DS_CLOCK_BASE 946684800u
static inline unsigned calendarSeconds(const unsigned char raw[7],unsigned status){
    unsigned fields[7];
    for(unsigned i=0;i<7;i++){
        unsigned b=raw[i];
        if(i==4)b&=0x3f;
        if((b&15)>9||(b>>4)>9)return 0;
        fields[i]=(b>>4)*10+(b&15);
    }
    unsigned y=fields[0],m=fields[1],d=fields[2],h=fields[4];
    if(!m||m>12||!d||h>=24||fields[5]>=60||fields[6]>=60)return 0;
    if(!(status&2)){
        if(h>12)return 0;
        if(h==12)h=0;
        if(raw[4]&0x40)h+=12;
    }
    static const unsigned short before[]={0,31,59,90,120,151,181,212,243,273,304,334,365};
    unsigned leap=!(y&3);
    if(d>(unsigned)(before[m]-before[m-1])+(m==2&&leap))return 0;
    unsigned days=y*365+((y+3)>>2)+before[m-1]+(m>2&&leap)+d-1;
    return DS_CLOCK_BASE+((days*24+h)*60+fields[5])*60+fields[6];
}
