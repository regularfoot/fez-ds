#pragma once
#include "../village/opening.hpp"
#include "../village/movie.hpp"

#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
namespace campaign {
// The opening archive is also used in the middle of a running game. Leave
// the active room and save buffers intact. Only borrow the current frame.
struct IntroPlayer {
    Viewer& v;
    unsigned current=~0u;
    void image(unsigned n){
        auto file=village::cartridge[5];
        if(n>=opening::Total)fault(13);
        constexpr unsigned bytes=((opening::Total+2)*4+511)&~511u;
        static_assert(bytes<=sizeof v.bytes);
        if(current==~0u&&!village::card::read(file.pos,v.bytes,bytes))fault(13);
        auto h=reinterpret_cast<unsigned*>(v.bytes);
        if(*h++!=opening::Code)fault(13);
        unsigned start=h[n];
        if(current==start)return;
        do{++n;}while(n<opening::Total&&h[n]==start);
        unsigned size=h[n]-start;
        if(!size||size>sizeof v.depth||h[n]>file.bytes||(size|start)&511||
           !village::card::read(file.pos+start,v.depth,size)||
           !opening::unpack(reinterpret_cast<const uint16_t*>(v.depth),size/2,v.pixels))fault(13);
        v.celId=0;current=start;
    }
    __attribute__((noinline)) void movie(const Finale& e){
        using opening::Film;
        static_assert(opening::FilmBytes<=sizeof v.sprite);
        auto file=village::cartridge[5];
        auto& film=*reinterpret_cast<const Film*>(v.sprite);
        auto* dir=reinterpret_cast<unsigned*>(v.bytes);
        constexpr unsigned at=opening::Total+1;
        if(current==~0u){
            if(!village::card::read(file.pos,v.bytes,((at+128)/128)*512)||
               dir[0]!=opening::Code||file.bytes<opening::FilmBytes||
               dir[at]>file.bytes-opening::FilmBytes||
               !village::card::read(file.pos+dir[at],v.sprite,opening::FilmBytes))fault(13);
            v.celId=0;v.gemFrame=~0u;
        }
        unsigned shot=e.film>=Finale::Space?Film::Abstract+e.film-Finale::Space:e.film-Finale::GridWait;
        if(shot>=Film::Shots)fault(13);
        unsigned first=film.first[shot],end=film.first[shot+1];
        if(end<=first||end>Film::Capacity)fault(13);
        unsigned frame=first+unsigned(e.time/(Tick*Film::Stride)+.01f);
        if(frame>=end)frame=end-1;
        if(frame==current)return;
        unsigned start=film.offset[frame],size=film.offset[frame+1]-start;
        if(!size||size>sizeof v.depth||film.offset[frame+1]>file.bytes-dir[at]||
           ((size|start)&511))fault(13);
        if(size==sizeof v.pixels){
            if(!village::card::read(file.pos+dir[at]+start,v.pixels,size))fault(13);
        }else{
            if(!village::card::read(file.pos+dir[at]+start,v.depth,size))fault(13);
            unsigned n;memcpy(&n,v.depth,4);
            if(!n||n>size-4||!packed::decode(reinterpret_cast<const uint8_t*>(v.depth)+4,n,
                reinterpret_cast<uint8_t*>(v.pixels),sizeof v.pixels))fault(13);
        }
        current=frame;
    }
    void boot(float t){
        if(t>=3)image(t>4?opening::Check:opening::Diagnostics);
        int start=t<=3?0:t>=4?192:int((t-3)*210);
        for(int j=start*256;j<192*256;j++)v.pixels[j]=0x8000;
    }
    void show(){
        unsigned next=(IO16(0x0400000e)&0x800)?0:1;
        copy(MAIN+65536*next,v.pixels);
        blank();IO16(0x0400000e)=0x4084|(next<<11);
    }
    __attribute__((noinline)) void replay(village::Sound& sound,Display& hud,bool glitch){
        using namespace opening;
        using village::Fx;
        IO16(0x0400006c)=0;
        sound.music.stream(0,0);
        auto clear=[&](){for(unsigned i=0;i<49152;i++)hud.p[i]=0x8000;};
        clear();blank();copy(SUB,hud.p);hud.cached=false;
        unsigned last=village::controller();
        const unsigned length[]={195,113,150,0,300,453};
        for(unsigned scene=0;scene<6;scene++){
            if(!scene)sound.play(Fx::Polytron,5);
            if(scene==2)sound.play(Fx::TrixelIn,5);
            // The original LowerScreen stays blank throughout Restart.
            if(scene==4)sound.play(Fx::LogoZoom,5);
            if(scene==5)sound.play(Fx::Stars,5);
            unsigned stamp=IO16(0x0400010c),elapsed=0,previous=~0u;
            bool out=false,pulse=false;
            for(;;){
                unsigned t=elapsed/546;
                if(length[scene]&&t>=length[scene])break;
                unsigned held=village::controller(),hit=held&~last;last=held;
                if(scene<3&&(hit&8)){scene=2;break;}
                if(scene!=3?(hit&(1|2|8|1024)):(t>=45&&(hit&9)))break;
                if(scene==2&&t>=120&&!out){out=true;sound.play(Fx::TrixelOut,5);}
                if(scene==3||scene==4)sound.music.title();
                else if(scene==5)sound.music.stream(0,0);
                unsigned n=scene==0?t/3:scene==1?unsigned(Trap):scene==2?Trixel+t/3:
                    scene==3?LogoIdle+(t/3)%32:(scene==4?Flight:Journey)+t/3;
                if(scene==3&&glitch&&t>=45&&(t-45)%79<7){
                    unsigned k=(t-45)/79;
                    n=Pulse+(k*3+((t-45)%79)/4)%8;
                    if(!pulse)sound.play(k%2?Fx::Glitch1:Fx::Glitch2,5);
                    pulse=true;
                }else pulse=false;
                if(n!=previous){image(n);show();previous=n;}else blank();
                unsigned fade=scene==3&&t<45?16-t*16/45:
                    scene==1?(t<8?16-t*2:t>98?t-98:0):0;
                IO16(0x0400006c)=fade?0x4000|fade:0;
                unsigned now=IO16(0x0400010c);elapsed+=(now-stamp)&65535;stamp=now;
            }
            sound.stop(5);IO16(0x0400006c)=0;
        }
        sound.music.stream(0,0);
    }
    void approach(const Game& g,village::Sound& sound){
        blank();IO16(0x0400006c)=0x8010;
        v.paint(g);show();
        auto dst=MAIN+((IO16(0x0400000e)&0x800)?65536:0);
        for(int i=49152;i<65536;i++)dst[i]=0;
        *reinterpret_cast<volatile Pixel*>(0x05000000)=0;
        sound.play(village::Fx::ZoomIn,5);
        unsigned last=village::controller();
        for(unsigned t=0;t<=360;t++){
            sound.music.stream(0,0);
            auto held=village::controller();
            if(held&~last&9){sound.stop(5);t=360;}
            last=held;
            float u=(360-t)/360.f;
            int k=int(fminf(32767,256+50944*u*u*u));
            blank();IO32(0x04000030)=k;IO32(0x04000034)=k<<16;
            IO32(0x04000038)=128*(256-k);IO32(0x0400003c)=96*(256-k);
            IO16(0x0400006c)=t<180?0x8000|(16-t*16/180):0;
        }
    }
};
}
#pragma GCC pop_options
