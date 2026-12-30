#pragma once
typedef unsigned short Ink;
#define RGB(c) (0x8000|(((c)>>19)&31)|(((c)>>6)&992)|(((unsigned)(c)<<7)&31744))
enum { NIGHT=RGB(0x191b36), SHADE=RGB(0x303257), INK=RGB(0x4e4370),
       PETAL=RGB(0xfc8375), GOLD=RGB(0xffbf55), WHITE=RGB(0xfff4ce),
       SURF=RGB(0x75edca), LEAF=RGB(0x32b5a4), TEAL=RGB(0x176579) };
static void box(Ink *buf,int x,int y,int w,int h,Ink c) {
    int x0=limit(x,0,256),x1=limit(x+w,0,256),y0=limit(y,0,192),y1=limit(y+h,0,192);
    for(int j=y0;j<y1;j++) for(int i=x0;i<x1;i++) buf[j*256+i]=c;
}
#define B(...) box(p,__VA_ARGS__)
// Five short rows packed together. Tiny labels for the lower LCD.
static const unsigned short glyphs[]={
    0x2bea,0x6bae,0x3923,0x6b6e,0x79a7,0x79a4,0x396b,0x5bed,0x7497,
    0x124a,0x5bad,0x4927,0x5fed,0x5ffd,0x2b6a,0x6ba4,0x2b7b,0x6bad,
    0x388e,0x7492,0x5b6f,0x5b6a,0x5bfd,0x5aad,0x5a92,0x72a7
};
static inline void label(Ink *p,int x,int y,int s,const char *t,Ink c) {
    for(;*t;t++,x+=s*4) {
        if(*t<'A'||*t>'Z') continue;
        int g=glyphs[*t-'A'];
        for(int i=0;i<15;i++) if(g&(1<<(14-i))) B(x+(i%3)*s,y+i/3*s,s,s,c);
    }
}
static void spark(Ink *p,int x,int y,int r,Ink c) {
    B(x-r,y,2*r+1,1,c); B(x,y-r,1,2*r+1,c);
}
