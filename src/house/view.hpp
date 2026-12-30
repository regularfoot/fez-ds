#pragma once
#include "game.hpp"
using namespace bedroom;
#include "canvas.hpp"
#include "../lcd.h"

extern "C" uint8_t house_data[];
static const Pixel* backdrop(int mode,const uint8_t* src=house_data) {
    return reinterpret_cast<const Pixel*>(src)+layer(mode)*Area;
}
// BG3 uses 8.8 fixed point. At 2x, show 128x96 native texels, letting
// the camera reach into the border near a wall instead of clipping the head.
static void camera(int mode,int playerX,unsigned scale=0) {
    const unsigned step=scale?scale:mode==Large?128:256;
    int pan=playerX<76?playerX-76:playerX>180?playerX-180:0;
    IO32(0x04000030)=step;
    IO32(0x04000034)=step<<16;
    int margin=(256-int(step))/2;
    IO32(0x04000038)=128*(256-step)+256*limit(pan,-margin,margin);
    IO32(0x0400003c)=96*(256-step);
}
struct Stamp {
    const GomezLibrary::Cel* cel;
    int x,y,w,h;
    bool mirror;
    void locate(const Room& r,const Session& game) {
        const Player& g=game.player;
        auto a=g.animation(r);
        cel=&r.cel(a.clip,a.frame);
        const Frame& f=cel->frame;
        int scale=scales[layer(game.zoom)];
        w=(f.w*scale+8)/16; h=(f.h*scale+8)/16;
        int anchor=int(g.spriteAnchor(r,f)*scale/16+.5f);
        mirror=g.left;
        x=screenX(r,r.across(g.pos),scale)-(mirror?w-anchor:anchor);
        y=screenY(r,game.soles(),scale)-h;
    }
    void erase(const Pixel* bg,volatile Pixel* target=MAIN) const {
        for(int j=limit(y,0,Height);j<limit(y+h,0,Height);++j)
            for(int i=limit(x,0,Width);i<limit(x+w,0,Width);++i)
                target[j*Width+i]=bg[j*Width+i];
    }
    void paint(const Metadata& m,volatile Pixel* target=MAIN) const {
        const auto& f=cel->frame;
        int du=(f.w<<12)/w,dv=(f.h<<12)/h;
        for(int j=0;j<h;++j) {
            if(unsigned(y+j)>=Height) continue;
            const auto* line=gomez.pixels.data+cel->offset+((dv*j+dv/2)>>12)*f.w;
            for(int i=0;i<w;++i) {
                int col=x+(mirror?w-1-i:i);
                if(unsigned(col)>=Width) continue;
                Pixel c=m.palette[line[(du*i+du/2)>>12]];
                if(c) target[(y+j)*Width+col]=c;
            }
        }
    }
};

// Each 128 KiB page remembers the sprite previously painted on that page.
// Only expose it after the complete erase, redraw and camera update.
struct BedroomPages {
    Stamp old[2]{};
    int scale[2]={-1,-1};
    unsigned active=(IO16(0x0400000e)>>11)&1;
    void invalidate(){scale[0]=scale[1]=-1;}
    void prepare(const Room& room,const Session& game,const Metadata& m,const Pixel* bg){
        active^=1;
        auto target=MAIN+active*65536;
        if(scale[active]!=game.zoom)copy(target,bg);
        else old[active].erase(bg,target);
        auto& next=old[active];
        next.locate(room,game);
        next.paint(m,target);
        scale[active]=game.zoom;
    }
    void show(int zoom,int x,unsigned step=0)const{
        camera(zoom,x,step);
        IO16(0x0400000e)=0x4084|(active<<11);
    }
};

enum Hint {Normal,Doorway,Hanging,OnShelf,ComingBack};
static inline Hint hint(const Session& game,const Room& r) {
    const auto& g=game.player;
    if(game.door()) return ComingBack;
    if(g.hanging>=0 || g.pulling()) return Hanging;
    if(g.atDoor(r)) return Doorway;
    if(g.grounded && g.pos.y>r.info.spawn.y) return OnShelf;
    return Normal;
}
static inline void chart(Pixel* p,const Room& room,Hint state,bool exit=false) {
    const Pixel space=RGB(0x0b0c21),line=RGB(0x494065),paper=RGB(0xffedc4);
    B(0,0,256,192,space);
    unsigned seed=123456;
    for(int i=0;i<165;i++) {
        seed=1664525u*seed+1013904223u;
        int x=seed>>24, y=27+((seed>>13)&127);
        spark(p,x,y,i%17?0:1,i%17?line:RGB(0xbb9bbc));
    }
    label(p,77,12,2,"GOMEZ S HOUSE",paper);B(119,11,2,4,paper);
    for(int x=56;x<=200;x+=144) {
        B(x-10,16,21,1,line);diamond(p,x,16,3,GOLD);
    }
    // A small cutaway on the lower LCD. The entrance, platforms and live
    // marker use the same transform as the collision query.
    B(59,33,138,106,RGB(0x49324b)); B(61,35,134,102,GOLD);
    B(62,36,132,100,space); B(64,38,128,96,RGB(0x2d2448));
    for(int i=0;i<6;i++) for(int j=0;j<8;j++) {
        B(65+j*16,39+i*16,14,14,RGB(0x352c52));
        B(67+j*16,41+i*16,10,10,RGB(0x31274b));
    }
    auto d=room.doors[0];
    int doorX=screenX(room,d.left,16),doorY=screenY(room,d.top,16)-10;
    B(doorX-2,doorY-2,20,34,line); B(doorX,doorY,16,32,space);
    B(doorX+11,doorY+17,2,2,GOLD);
    B(65,125,43,9,RGB(0x79405a)); B(66,125,14,3,paper);
    for(int i=0;i<6;++i)B(67+4*i,84-i%3*2,3,7+i%3*2,i&1?PETAL:LEAF);
    B(150,121,15,7,PETAL);B(175,121,14,7,PETAL);
    B(155,128,2,6,line);B(181,128,2,6,line);
    B(162,117,15,17,RGB(0xae5061));B(164,119,11,12,GOLD);
    B(166,121,7,8,TEAL);B(168,123,3,4,space);
    for(int x=153;x<=183;x+=30) {B(x,110,1,11,line);B(x-6,110,13,2,GOLD);}
    for(const auto& floor:room.supports()) if(floor.kind==1) {
        int x=screenX(room,floor.lo,16),y=screenY(room,floor.y,16)-10;
        B(x,y,screenX(room,floor.hi,16)-x,2,SURF);
    }
    B(64,133,128,1,SURF);
    const char* text=state==Doorway?"UP  ENTER":state==Hanging?"UP  CLIMB    DOWN  DROP":
        state==OnShelf?"DOWN + A  HANG":state==ComingBack?(exit?"TO THE VILLAGE":"RETURNING HOME"):"LEFT RIGHT  MOVE    A  JUMP";
    int n=0;while(text[n])n++;
    label(p,129-4*n,150,2,text,WHITE);
    if(state==OnShelf) spark(p,116,154,3,GOLD);
    B(26,168,204,1,line);
    label(p,49,177,1,"SELECT",GOLD);label(p,78,177,1,"ZOOM",paper);
    diamond(p,128,179,2,line);
    label(p,161,177,1,"START",GOLD);label(p,186,177,1,"RESET",paper);
}
static inline void mark(int x,int y) {
    for(int j=-3;j<=3;++j) {
        int n=3-(j<0?-j:j);
        for(int i=-n;i<=n;++i)
            SUB[(y+j)*Width+x+i]=i==-n||i==n?RGB(0xff516c):int(WHITE);
    }
}
[[maybe_unused]] alignas(4) static Pixel lower[Area];
