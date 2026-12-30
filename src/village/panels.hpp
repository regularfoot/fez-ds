#pragma once
#include "cards.hpp"
#include "packed.hpp"
#ifdef FEZ_FULL
#include "cartridge.hpp"
#else
#include <cstdio>
#endif

#if defined(FEZ_FULL)||defined(FEZ_HOST_CARDS)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
namespace cards {
using namespace village;
using Ink=uint16_t;
#ifdef FEZ_FULL
inline unsigned end(){return cartridge[5].pos+cartridge[5].bytes;}
inline unsigned size(){return cartridge[5].bytes;}
inline bool sector(unsigned pos,void* out,unsigned n){return card::read(pos,out,n);}
#else
inline unsigned archiveReads=0;
inline const char* archivePath="build/campaign/cards.bin";
inline FILE* archive(){static FILE* f=std::fopen(archivePath,"rb");return f;}
inline unsigned size(){
    auto f=archive();static unsigned n=0;
    if(f&&!n){std::fseek(f,0,SEEK_END);n=std::ftell(f);}
    return n;
}
inline unsigned end(){return size();}
inline bool sector(unsigned pos,void* out,unsigned n){
    auto f=archive();
    ++archiveReads;
    return f&&!(pos%512)&&!(n%512)&&!std::fseek(f,pos,SEEK_SET)&&std::fread(out,1,n,f)==n;
}
#endif
// Card offsets are relative to the end of opening.bin on the handheld
// and to the end of cards.bin in the host probes. Look up a different
// language only on entry or when a menu changes the selection.
struct Active {
    Language lang{};
    unsigned index=0,primary=0,mask=0;
    bool multiple()const{return mask&(mask-1);}
    bool select(unsigned code=0,int delta=0){
        alignas(4) Catalog book;
        if(size()<512||!sector(end()-512,&book,512)||book.magic!=book.Magic||
           book.length>size()||book.primary>=Languages||book.mask>=(1u<<Languages)||
           !(book.mask&(1u<<book.primary)))return false;
        unsigned i=book.primary;
        for(unsigned j=0;j<Languages;j++)if((book.mask&(1u<<j))&&book.entries[j].code==code)i=j;
        if(delta)do{i=(i+(delta<0?Languages-1:1))%Languages;}while(!(book.mask&(1u<<i)));
        auto& next=book.entries[i];
        if(!next.code||!next.pages||next.pages>Limit||!next.credits||next.credits>256||
           !next.letters||next.letters>159||((next.directory|next.script)&511)||
           next.directory<Directory+512||next.script>book.length||
           next.script<next.directory+sizeof(Cues)+512+next.pages*444)return false;
        *this={next,i,book.primary,book.mask};
        return true;
    }
};
inline Active active;
inline Image lookup(unsigned id){
    static unsigned key=~0u;
    static Image record[64];
    if(id>=Count||(!active.mask&&!active.select()))return {};
    unsigned pos=end()-active.lang.directory+512*(id/64);
    if(pos!=key){
        if(!sector(pos,record,512)){key=~0u;return {};}
        key=pos;
    }
    Image d=record[id%64];
    unsigned n=d.sectors?512*d.sectors:unsigned(d.w)*d.h*2;
    if(!d.w||d.w>256||!d.h||d.h>192||(d.back&511)||d.back>size()||
       d.back<active.lang.directory+n)return {};
    return d;
}
// Keep only one decompressed chunk and one input window. A chunk can
// cross a sector boundary. Never ask ARM7 to read into VRAM or beyond
// the last sector of the card, including malformed length prefixes.
struct Window {
    alignas(4) uint8_t bytes[2*Chunk+512];
    unsigned pos=0,remaining=0,begin=0,limit=0;
    const uint8_t* take(unsigned count){
        if(count>limit-begin){
            unsigned left=limit-begin;
            unsigned n=(sizeof bytes-left)&~511u;
            if(n>remaining)n=remaining;
            if(count>left+n)return nullptr;
            // Keep the new sector read word aligned.
            unsigned pad=(-left)&3;
            // limit is word aligned, hence pad <= begin.
            for(unsigned i=0;i<left;++i)bytes[pad+i]=bytes[begin+i];
            begin=pad;limit=pad+left;
            if(!sector(pos,bytes+limit,n))return nullptr;
            remaining-=n;pos+=n;limit+=n;
        }
        begin+=count;
        return bytes+begin-count;
    }
    bool next(Ink* out,unsigned n){
        auto prefix=take(2);if(!prefix)return false;
        unsigned length=prefix[0]|unsigned(prefix[1])<<8;
        if(!length||length>n)return false;
        auto src=take(length);if(!src)return false;
        if(length==n){memcpy(out,src,n);return true;}
        return fez::packed::decode(src,length,reinterpret_cast<uint8_t*>(out),n);
    }
};
using Put=void(*)(void*,unsigned,Ink*,unsigned);
__attribute__((noinline)) inline bool stream(Image d,void* context,Put put){
    if(!d.w)return false;
    alignas(4) Ink buf[Chunk];
    Window input;
    input.pos=end()-d.back;input.remaining=512*d.sectors;
    unsigned n=d.w*d.h;
    for(unsigned base=0;base<n;base+=Chunk){
        unsigned amount=n-base;if(amount>Chunk)amount=Chunk;
        if(d.sectors){
            if(!input.next(buf,amount*2))return false;
        }else if(!sector(input.pos+base*2,buf,(amount*2+511)&~511u))return false;
        put(context,base,buf,amount);
    }
    return true;
}
template<class Write> bool read(Image d,Write write){
    return stream(d,&write,[](void* p,unsigned at,Ink* src,unsigned n){(*static_cast<Write*>(p))(at,src,n);});
}
// Door thumbnails are common to all translations. A stationary player
// incurs one cartridge read on acquiring the target, none while it turns.
inline const Ink* postcard(unsigned number){
    static unsigned key=~0u;
    static Ink sample[PreviewSize*PreviewSize];
    if(number==key)return sample;
    auto d=lookup(number);
    if(d.w!=PreviewSize||d.h!=PreviewSize)return nullptr;
    key=~0u;
    if(!read(d,[](unsigned at,Ink* src,unsigned n){
        for(unsigned j=0;j<n;++j)sample[at+j]=src[j];
    }))return nullptr;
    key=number;
    return sample;
}
inline void clear(Ink* p,Ink ink=0x8000){
    for(int i=0;i<49152;i++)p[i]=ink;
}
// The lower LCD and the inventory share one native 256x192 star field.
// Save only pixels that differ from opaque black. If another asset set
// exceeds the small cache, the original streaming path remains exact.
inline bool stars(Ink* dst,unsigned width=256){
    struct Dot {uint16_t pos,ink;};
    static Dot dots[720]; // 699 lit pixels in the original panel.
    static unsigned count;
    static bool ready;
    if(ready){
        if(width==256)clear(dst);
        else for(unsigned y=0;y<192;++y)for(unsigned x=0;x<width;++x)dst[y*256+x]=0x8000;
        for(unsigned j=0;j<count;++j)if((dots[j].pos&255)<width)
            dst[dots[j].pos]=dots[j].ink;
        return true;
    }
    auto d=lookup(Stars);
    if(d.w!=256||d.h!=192)return false;
    count=0;
    bool ok=read(d,[&](unsigned at,Ink* src,unsigned n){
        for(unsigned i=0;i<n;++i){
            unsigned pos=at+i;
            Ink ink=src[i]?src[i]:0x8000;
            if((pos&255)<width)dst[pos]=ink;
            if(ink==0x8000)continue;
            if(count<sizeof dots/sizeof dots[0])dots[count]={uint16_t(pos),ink};
            ++count;
        }
    });
    ready=ok&&count<=sizeof dots/sizeof dots[0];
    return ok;
}
inline bool sheet(unsigned id,Ink* dst,bool transparent=false){
    if(id==Stars&&!transparent)return stars(dst);
    auto d=lookup(id);if(d.w!=256||d.h!=192)return false;
    return read(d,[&](unsigned at,Ink* src,unsigned n){
        for(unsigned j=0;j<n;j++)if(!transparent||src[j])dst[at+j]=src[j]?src[j]:0x8000;
    });
}
// A lid opening can interrupt a door fade, when saving or leaving
// the current room would be unsafe. Keep the localized pause title,
// border and Back hint, centring just the selected Resume row.
inline bool resumeSheet(Ink* dst){
    auto d=lookup(Pause);
    if(d.w!=256||d.h!=192||!stars(dst))return false;
    return read(d,[&](unsigned at,Ink* src,unsigned n){
        for(unsigned j=0;j<n;++j){
            unsigned pos=at+j,y=pos>>8,x=pos&255;
            if(y>=40&&y<160&&x>=10&&x<246){
                if(y<52||y>=76)continue;
                pos+=36*256;
            }
            dst[pos]=src[j]?src[j]:0x8000;
        }
    });
}
inline bool stamp(Ink* dst,unsigned id,int x,int y){
    auto d=lookup(id);
    return read(d,[&](unsigned at,Ink* src,unsigned n){
        int u=at%d.w,v=at/d.w;
        for(unsigned j=0;j<n;j++){
            if(src[j]&&unsigned(u+x)<256&&unsigned(v+y)<192)dst[(v+y)*256+u+x]=src[j];
            if(++u==d.w){u=0;v++;}
        }
    });
}
inline void line(Ink* p,int x,int y,int w,int h,Ink c){
    for(int j=y;j<y+h;j++)if(unsigned(j)<192)
        for(int i=x;i<x+w;i++)if(unsigned(i)<256)p[j*256+i]=c;
}
inline void border(Ink* p,int x,int y,int w,int h,Ink c){
    line(p,x,y,w,1,c);line(p,x,y+h-1,w,1,c);line(p,x,y,1,h,c);line(p,x+w-1,y,1,h,c);
}
template<class Canvas> void counters(Canvas& c,unsigned parts,unsigned cubes,unsigned anti,unsigned keys,int paper=-1){
    sheet(paper<0?unsigned(Stars):unsigned(Front)+paper,c.p);
    // The pre-rendered reverse of the treasure map includes the sample
    // counters. Clear that column using the identical star field.
    if(paper>=0)stars(c.p,64);
    int y=96-26-(1+int(parts!=0)+int(anti!=0))*41/2;
    auto row=[&](unsigned picture,unsigned count){
        stamp(c.p,picture,3,y);
        char16_t n[]={char16_t(48+count/10),char16_t(48+count%10),0};
        c.text(57,y+18,n+(count<10),65535,false);
        y+=41;
    };
    if(parts)row(Icons+2+parts,parts);
    row(Icons,cubes);
    if(anti)row(Icons+1,anti);
    row(Icons+2,keys);
}
inline void node(Ink* p,unsigned id,int cx,int cy,int n,bool seen,bool current,bool done){
    if(!n||unsigned(n)>NodeSample::Max)return;
    int x=cx-n/2,y=cy-n/2;
    Ink color=done?0x9f7f:seen?65535:0xbdef;
    border(p,x-1,y-1,n+2,n+2,color);
    if(current)border(p,x-2,y-2,n+4,n+4,color);
    line(p,x,y,n,n,0x8000);
    if(!seen)return;
    auto d=lookup(Node+id);
    if(d.w!=64||d.h!=64)return;
    NodeSample tex(n);
    read(d,[&](unsigned at,Ink* src,unsigned count){
        for(int j=0;j<n;j++){
            unsigned start=tex.at[j]*64;
            if(start<at||start>=at+count||unsigned(y+j)>=192)continue;
            for(int i=0;i<n;i++)if(unsigned(x+i)<256)
                p[(y+j)*256+x+i]=src[start-at+tex.at[i]];
        }
    });
}
template<class Draw> void region(Ink* p,unsigned count,Draw draw){
    int size=count<=8?32:count<=16?26:19;
    for(unsigned i=0;i<count;i++){
        int side=i%4,n=(count+3-side)/4;
        int shift=(2*int(i/4)-n+1)*(size+5)/2,d=size==32?62:68;
        int dx=side&1?(side==1?d:-d):shift,dy=side&1?shift:(side==0?-d:d);
        int x=166+dx,y=96+dy;
        line(p,(side&1)&&x>166?166:x,!(side&1)&&y>96?96:y,(side&1?(dx<0?-dx:dx):0)+1,(side&1?0:(dy<0?-dy:dy))+1,0xbdef);
        draw(i,x,y,size);
    }
    draw(count,166,96,77);
}

// The top LCD uses a transparent 256x192 bitmap sprite layer in banks
// E,F,G. It stays at LCD resolution at every game zoom. Leave the room
// and sky pages untouched, including when a pause page is dismissed.
struct Top {
    unsigned id=~0u;
    Image d{};
#ifdef FEZ_FULL
    static Ink* pixels(){return reinterpret_cast<Ink*>(0x06400000);}
    void hide(){
        IO32(0x04000000)&=~(1u<<12);id=~0u;
    }
    void allocate(){
        hide();
        IO8(0x04000244)=0x82;IO8(0x04000245)=0x92;IO8(0x04000246)=0x9a;
    }
    void show(int x,int y){
        unsigned k=0;
        for(int j=0;j<d.h;j+=64)for(int i=0;i<d.w;i+=64){
            unsigned addr=0x07000000+8*k++;
            IO16(addr)=0xc00|((y+j)&255);
            IO16(addr+2)=0xc000|((x+i)&511);
            IO16(addr+4)=0xf000|(j*4+i/8);
        }
        for(;k<128;k++)IO16(0x07000000+8*k)=0x200;
        IO32(0x04000000)=(IO32(0x04000000)&~0x40u)|0x1020;
    }
    void frame(Ink* src,bool first){
        // Paint offscreen, then replace the OBJ pixels in the vertical
        // blank. Do not drop the visible layer while the SD is busy.
        blank();
        if(first){
            IO16(0x05000000)=0;
            IO32(0x04000000)=0x10025;
            IO16(0x0400006c)=0;
            allocate();
            d={0,256,192,0};
        }
        copy(pixels(),src);
        if(first)show(0,0);
    }
#else
    static Ink* pixels(){static Ink lcd[256*192];return lcd;}
    int screenX,screenY;
    void hide(){id=~0u;}
    void allocate(){hide();}
    void show(int x,int y){screenX=x;screenY=y;}
#endif
    unsigned written=0;
    Ink tail[16]{};
    int tailX=-1;
    bool flipped=false;
    void letter(bool big,unsigned n){
        const unsigned base=big?LargeMail:Mail;
        const auto ink=lookup(base+1);
        if(ink.w!=256){hide();return;}
        if(n>ink.h)n=ink.h;
        // Compositing the world resets DISPCNT each frame. Re-enable the
        // cached OBJ layer even when this tick reveals no new ink.
        if(id==2*base&&n<written)hide();
        if(id!=2*base)written=0;
        unsigned page=(id!=2*base&&n==ink.h)?base+2:base;
        bubble(page,112,165,190,false,false,true);
        if(id!=2*base)return;
        // Keep the paper visible even when the cartridge stalls. If A
        // skips to the end there is no need to read all intervening glyphs.
        if(n==ink.h&&n>written+4){
            stamp(pixels(),base+2,0,0);
            written=n;
        }
        while(written<n){
            alignas(4) uint16_t row[256];
            if(!sector(end()-ink.back+written*512,row,512))return;
            bool single=row[0]&0x8000;
            unsigned count=row[0]&0x7fff;
            if(count>(single?254u:127u))return;
            for(unsigned k=0;k<count;k++){
                unsigned at=row[single?2+k:1+2*k];
                if(at/256<d.h&&at%256<d.w)pixels()[at]=row[single?1:2+2*k];
            }
            ++written;
        }
        if(written==ink.h)id=2*(base+2);
    }
    void bubble(unsigned next,int x,int head,int feet,bool prompt,bool vertical=false,bool center=false){
        unsigned key=2*next+prompt;
        bool speech=next>=Dialogue&&next<Scroll&&!vertical&&!center;
        auto below=[&](int height){return speech&&head-height<4&&feet+3+height<=188;};
        if(id==key&&speech&&flipped!=below(d.h-4*prompt))id=~0u;
        if(id!=key){
            allocate();d=lookup(next);
            if(!d.w)return;
            int w=d.w,h=d.h;
            if(prompt){w+=2;if(w>256)w=256;h+=4;if(h>192)h=192;}
            // OBJ VRAM ignores byte writes. A plain zero loop may become
            // a byte memset and leave parts of the pause page behind.
            const int span=(w+63)&~63,rows=(h+63)&~63;
            for(int j=0;j<rows;j++){
#ifdef FEZ_FULL
                auto out=reinterpret_cast<volatile unsigned*>(pixels()+256*j);
                for(int i=0;i<span/2;i++)out[i]=0;
#else
                for(int i=0;i<span;i++)pixels()[256*j+i]=0;
#endif
            }
            flipped=below(d.h);
            int shift=flipped?4:0;
            stamp(pixels(),next,0,shift);
            // The body clamps to the LCD. Cache just the 4x4 tail and
            // move it independently as the actor approaches either edge.
            if(speech){
                for(int j=0;j<16;++j){
                    auto& ink=pixels()[256*(d.h-4+shift+j/4)+d.w/2-3+j%4];
                    tail[j]=ink;ink=0;
                }
                tailX=-1;
            }
            if(prompt)stamp(pixels(),Prompt,d.w-6,d.h+shift-(vertical?4:8));
            d.w=w;d.h=h;id=key;
#ifdef FEZ_FULL
            // A card read can extend past VBlank. Avoid enabling the new
            // page in the middle of the visible scan.
            if(IO16(0x04000006)<192)blank();
#endif
        }
        int width=d.w-2*prompt,height=d.h-4*prompt;
        int left=vertical?x:x-width/2,top=flipped?feet+3:head-height;
        if(left<4)left=4;
        if(left+d.w>252)left=252-d.w;
        if(top<4)top=4;
        if(top+d.h>188)top=188-d.h;
        if(speech){
            int pos=x-left;
            pos=(pos<8?8:pos>width-8?width-8:pos)-3;
            if(pos!=tailX){
                auto* out=pixels()+(flipped?0:height-4)*256;
                if(tailX>=0)for(int j=0;j<16;++j)out[256*(j/4)+tailX+j%4]=0;
                for(int j=0;j<16;++j)
                    out[256*(j/4)+pos+j%4]=tail[flipped?(j^12):j];
                tailX=pos;
            }
        }
        show(left,top);
    }
};
inline Top top;
}
#pragma GCC pop_options
#endif
