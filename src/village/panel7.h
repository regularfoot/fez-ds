#pragma once
// Publish the contact, its serial and both pixel coordinates together.
// Bit 31 marks a short signal gap, never a fresh touch. A slower ARM9
// can still tell a second stroke from the continuation of the first.
typedef struct { int k,b,max; } TouchAxis;
typedef struct { TouchAxis x,y; unsigned stroke,point,anchor,gaps; int down,codec,lifted,tracking; } Panel;
typedef enum { PenUp=2, StatusGap=3, SampleGap=5 } PanelGap;
static TouchAxis touchAxis(int a,int b,int x,int y,int size){
    int scale=size,offset=0;
    if(a>=0&&b<=4095&&b-a>=400&&x>=0&&y<size&&y-x>size/4){
        int k=((y-x)*4096+(b-a)/2)/(b-a);
        if(k>size/2&&k<2*size){
            scale=k;
            offset=x*4096-a*scale;
        }
    }
    TouchAxis axis={scale,offset,size-1};
    return axis;
}
static unsigned touchPixel(TouchAxis a,int v){
    int pixel=(v*a.k+a.b+2048)>>12;
    return pixel<0?0:pixel>a.max?a.max:pixel;
}
static unsigned panelRelease(Panel* p){
    p->down=p->lifted=p->tracking=0;p->anchor=p->point=p->gaps=0;
    return 0;
}
static void panelTrack(Panel* p,unsigned anchor){
    p->tracking=p->down&&anchor==p->anchor;
}
static unsigned panelGap(Panel* p,PanelGap grace){
    // Buffer not ready does not mean the user lifted the stylus.
    // Only the pen detector may split a fast stroke after one gap.
    if(grace==PenUp)p->lifted=1;
    // A broad fingertip can intermittently lose pressure even while
    // dragging. Keep the *original* stick centre through those periods.
    // Only the stroke claimed by the side camera gets this extension.
    unsigned limit=p->tracking?(grace==PenUp?10:grace==StatusGap?14:20):(unsigned)grace;
    if(!p->down||++p->gaps>limit)return panelRelease(p);
    return p->point|0x80000000u;
}
static unsigned panelEvent(Panel* p,int x,int y){
    if(x<=0||x>=4095||y<=0||y>=4095)return panelRelease(p);
    int px=touchPixel(p->x,x),py=touchPixel(p->y,y);
    if(p->tracking&&!p->gaps){
        // A single conversion at the origin must not snap the view
        // back. Confirm a large sudden return on the next sample.
        int dx=px-(int)(p->point&255),dy=py-(int)((p->point>>8)&255);
        int ax=px-(int)(p->anchor&255),ay=py-(int)((p->anchor>>8)&255);
        if(dx*dx+dy*dy>24*24&&ax*ax+ay*ay<=8*8)return panelGap(p,SampleGap);
    }
    if(p->lifted){
        // A quick tap elsewhere is a different contact. A fingertip
        // rolling across the resistive panel can break contact briefly.
        int dx=px-(int)(p->point&255),dy=py-(int)((p->point>>8)&255);
        int radius=12+9*(int)p->gaps;
        if(p->tracking)radius=radius>48?56:radius+8;
        if(dx*dx+dy*dy>radius*radius)p->down=p->tracking=0;
    }
    p->gaps=p->lifted=0;
    if(!p->down)p->stroke=(p->stroke+1)&16383;
    p->point=(p->stroke<<17)|65536|(py<<8)|px;
    if(!p->down){p->anchor=p->point;p->down=1;}
    return p->point;
}
#if defined(FEZ_DSI) || defined(PANEL_TEST)
// Ignore invalid conversions individually. A single high flag or
// saturated value in either batch must not reset the contact origin.
static unsigned panelAxis(const unsigned* raw){
    unsigned sorted[5],n=0;
    for(unsigned i=0;i<5;i++){
        unsigned value=raw[i];
        if(!value||value>=4095)continue;
        unsigned j=n++;
        while(j&&sorted[j-1]>value){sorted[j]=sorted[j-1];--j;}
        sorted[j]=value;
    }
    if(n<3)return 0;
    // Reject a batch of unrelated readings even when no validity flag
    // is set. Use the tightest group, independent of the two extremes.
    unsigned start=0;
    for(unsigned i=1;i+2<n;++i)
        if(sorted[i+2]-sorted[i]<sorted[start+2]-sorted[start])start=i;
    if(sorted[start+2]-sorted[start]>256)return 0;
    return sorted[start+1];
}
static unsigned panelBatch(Panel* p,const unsigned* raw){
    unsigned x=panelAxis(raw),y=panelAxis(raw+5);
    return x&&y?panelEvent(p,x,y):panelGap(p,SampleGap);
}
#endif
static unsigned middleReading(unsigned a,unsigned b,unsigned c){
    if(b>a){unsigned t=a;a=b;b=t;}
    return c>a?a:c<b?b:c;
}
// Touch and power share ARM7 with SD and sound. A stuck SPI transfer
// must not stop that service loop, even when no stylus is touching.
static unsigned panelFault;
static inline unsigned spiByte(volatile unsigned short* bus,unsigned ctl,unsigned v){
    if(panelFault)return 0;
    bus[0]=ctl;
    bus[1]=v;
    for(unsigned n=0;n<4096;n++)if(!(bus[0]&128))return bus[1]&255;
    bus[0]=0;
    panelFault=1;
    return 0;
}
#ifndef PANEL_TEST
#define TP_SPI 0x040001c0
// The same bus serves the power chip at boot and the panel during play.
static unsigned panelByte(unsigned ctl,unsigned v){
    return spiByte(&REG16(TP_SPI),ctl,v);
}
static unsigned penSample(unsigned cmd){
    panelByte(0x8a01,cmd);
    unsigned a=panelByte(0x8a01,0);
    unsigned b=panelByte(0x8201,0);
    return ((a&127)<<5)|(b>>3);
}
static unsigned penMedian(unsigned cmd){
    unsigned a=penSample(cmd),b=penSample(cmd);
    return middleReading(a,b,penSample(cmd));
}
#endif
#if defined(FEZ_DSI) || defined(PANEL_BUS_TEST)
static void panelWrite(unsigned reg,unsigned byte){
    panelByte(0x8a00,reg*2);
    panelByte(0x8200,byte);
}
static unsigned panelRead(unsigned reg){
    panelByte(0x8a00,reg*2+1);
    return panelByte(0x8200,0);
}
static void panelBits(unsigned reg,unsigned mask,unsigned value){
    panelWrite(reg,(panelRead(reg)&~mask)|value);
}
static int panelCodec(void){
    // Probe page selection before configuring the TWL ADC. A loader may
    // have left the touchscreen in its older NTR-compatible mode.
    panelWrite(0,3);
    if(panelRead(0)!=3)return 0;
    panelBits(14,128,0);
    panelBits(2,24,24);
    panelWrite(15,0xa0);
    panelBits(14,0x78,0x28);
    panelWrite(3,0x87);
    panelBits(5,7,4);
    panelBits(4,0x77,0x46);
    panelBits(18,7,0);
    panelBits(14,128,128);
    return 1;
}
static unsigned twlPanel(Panel* p){
    // Select control at the start of every scan. A failed transfer
    // can leave the device on page FC across scans or a lid cycle.
    panelWrite(0,3);
    unsigned status=panelRead(9);
    if(panelFault)return panelGap(p,SampleGap);
    if((status&0xc0)==0x40)return panelGap(p,PenUp);
    if((panelRead(14)&2)||panelFault)return panelGap(p,StatusGap);
    unsigned w[10];
    panelWrite(0,0xfc);
    panelByte(0x8a00,3);
    for(unsigned i=0;i<10;i++){
        unsigned h=panelByte(0x8a00,0);
        w[i]=h*256+panelByte(i==9?0x8200:0x8a00,0);
    }
    return panelFault?panelGap(p,SampleGap):panelBatch(p,w);
}
#endif
#ifndef PANEL_TEST
static void panelStart(Panel* p){
    // Firmware calibration mirrored by the loader. Fall back to the
    // full 12-bit range for missing or implausible copies.
    const volatile unsigned short* f=(const volatile unsigned short*)0x02fffcd8;
    p->x=touchAxis(f[0],f[3],f[2]&255,f[5]&255,256);
    p->y=touchAxis(f[1],f[4],f[2]>>8,f[5]>>8,192);
    p->stroke=p->codec=0;panelRelease(p);
#ifdef FEZ_DSI
    if(REG32(0x04004008)&&(p->codec=panelCodec()))return;
#endif
    penSample(0x84);
}
static unsigned panelScan(Panel* p){
    panelFault=0;
#ifdef FEZ_DSI
    if(p->codec){
        unsigned packet=twlPanel(p);
        // Re-arm the ADC once if it reports a contact but stops
        // delivering coordinates. Do not disturb an actual pen lift.
        if(p->tracking&&!p->lifted&&p->gaps==12)panelCodec();
        return packet;
    }
#endif
    if(REG16(0x04000136)&64)return panelGap(p,PenUp);
    int x=penMedian(0xd0),y=penMedian(0x90);
    if(REG16(0x04000136)&64)return panelGap(p,PenUp);
    if(panelFault||!x||!y||x>=4095||y>=4095)return panelGap(p,SampleGap);
    return panelEvent(p,x,y);
}
#endif
