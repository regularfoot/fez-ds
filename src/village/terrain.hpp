#pragma once
#include "footing_ds.hpp"
#include "sky.hpp"
#include "prizes.hpp"
#include "reward.hpp"
#include "projection.hpp"

namespace village {
// 256x256 wrapping BG3. Only replace newly exposed tiles and tiles
// touched by animated actors. Two half tiles share the wrap seam.
struct Field {
    Stage* bank;
    const View* face;
    const Pack* extra;
    int pose;
    int x0,y0,z0;
    const Pixel* picture;
    const uint8_t* depthMap;
    int loaded,night,indoorLeft,indoorTop;
    static Pixel shade(Pixel c,int n){
        if(!n||!c)return c;
        int r=(c&31)*(80-2*n),g=((c>>5)&31)*(80-2*n),b=((c>>10)&31)*(80-n);
        return (c&32768)|((r+40)/80)|(((g+40)/80)<<5)|(((b+40)/80)<<10);
    }
    int depth(const Pack& p,int x,int y) const {
        if(!face)return (extra?*extra:p).depth(angle,x,y);
        if(unsigned(x-x0)>=face->w||unsigned(y-y0)>=face->h)return -1024;
        return z0+2*(int(depthMap[(y-y0)*face->w+x-x0])-128);
    }
    __attribute__((noinline)) void inside(const Travel& game) {
        const auto& home=game.interior();
        face=game.extraView?&game.art().rooms[0].views[angle]:&home.views[angle];
        int id=game.visit*Angles+angle;
        bool newView=loaded!=id;
        if(newView) {
            game.art().load(face->image,*bank,home.data.bytes);
            loaded=id;
        }
        picture=bank->at<Pixel>(home.data.bytes);
        depthMap=reinterpret_cast<const uint8_t*>(picture+face->w*face->h);
        auto axis=game.basis();
        int cx=axis.x(home.info.focus),cy=row(home.info.focus.y);
        z0=axis.depth(home.info.focus);x0=cx+face->left;y0=cy+face->top;
        int hx=axis.x(game.player.pos),hy=row(game.player.pos.y)-12;
        auto clamp=[](int x,int mid,int radius){
            return x<mid-radius?mid-radius:x>mid+radius?mid+radius:x;
        };
        int sx=step/2-22,sy=step*3/8-20;
        left=clamp(cx,hx,sx)-128;
        top=clamp(cy,hy,sy)-96;
        if(!newView&&left==indoorLeft&&top==indoorTop){
            // The camera is clamped for most of a visit. Restore only
            // the cells touched by sprites since the last frame.
            for(unsigned row=0;row<32;row++){
                unsigned mask=damage[row];
                dirty[row]|=mask;
                damage[row]=0;
                while(mask){
                    unsigned col=__builtin_ctz(mask);
                    mask&=mask-1;
                    cache[row*32+col]=0;
                    for(int j=0;j<8;j++){
                        unsigned sy=row*8+j;
                        int y=top+int((sy-top)&255);
                        if(y>=top+192)continue;
                        auto out=ring+sy*256+col*8;
                        for(int k=0;k<8;k++){
                            int x=left+int((col*8+k-left)&255);
                            Pixel c=0;
                            if(unsigned(x-x0)<face->w&&unsigned(y-y0)<face->h)
                                c=picture[(y-y0)*face->w+x-x0];
                            out[k]=c?c:0x8400;
                        }
                    }
                }
            }
            return;
        }
        indoorLeft=left;indoorTop=top;
        memset(cache,0,sizeof cache);
        for(unsigned j=0;j<32;j++){dirty[j]=~0u;damage[j]=0;}
        for(int j=0;j<192;j++) {
            int y=j+top;
            auto dst=&ring[(y&255)*256];
            int x=left;
            while(x<left+256) {
                int n=256-(x&255);
                if(n>left+256-x)n=left+256-x;
                int a=x<x0?x0:x,b=x+n>x0+face->w?x0+face->w:x+n;
                if(unsigned(y-y0)>=face->h||b<a)a=b=x;
                auto line=dst+(x&255);
                for(int i=x;i<a;i++)*line++=0x8400;
                if(b>a) {
                    const Pixel* src=picture+(y-y0)*face->w+(a-x0);
                    for(int i=a;i<b;i++) {Pixel c=*src++;*line++=c?c:0x8400;}
                }
                for(int i=b;i<x+n;i++)*line++=0x8400;
                x+=n;
            }
        }
    }
    alignas(4) Pixel ring[256*256];
    unsigned cache[32*32];
    // Bits denote changed 8x8 cells of the wrapping hardware background.
    unsigned dirty[32],damage[32];
    template<class Emit> void spans(Emit emit) const{
        for(unsigned row=0;row<32;row++){
            unsigned mask=dirty[row];
            while(mask){
                unsigned col=__builtin_ctz(mask);
                unsigned bits=~(mask>>col);
                unsigned count=bits?__builtin_ctz(bits):32;
                emit(row,col,count);
                mask=col+count==32?0:mask&(~0u<<(col+count));
            }
        }
    }
    int left,top,angle,step,millGroup;
    int previousAngle,previousColumn,firstRow,lastRow;
    void clear() {
        for(auto& bits:dirty)bits=~0u;
        for(auto& bits:damage)bits=0;
        extra=nullptr;pose=-1;
        loaded=millGroup=previousAngle=-1;face=nullptr;night=0;
        for(auto& id:cache) id=~0u;
    }
    __attribute__((noinline)) void decode(const Pack& pack,unsigned tile,Pixel* dst,int stride) const {
        uint32_t info=pack.get<uint32_t>(pack.index)[tile];
        const Pixel* pal=pack.get<Pixel>(pack.colors+(info>>9));
        const int bits=info&7,count=1+((info&511)>>3);
        const uint8_t* src=reinterpret_cast<const uint8_t*>(pal+count);
        Pixel tinted[64];
        if(night) {
            for(int i=0;i<count;i++)tinted[i]=shade(pal[i],night);
            pal=tinted;
        }
        if(!bits) {
            uint32_t pair=pal[0]*0x10001u;
            for(int j=0;j<8;j++,dst+=stride) {
                auto p=reinterpret_cast<uint32_t*>(dst);
                p[0]=p[1]=p[2]=p[3]=pair;
            }
        } else {
            const unsigned mask=(1u<<bits)-1;
            for(int j=0;j<8;j++,dst+=stride,src+=bits) {
                unsigned v=src[0];
                if(bits>=2)v|=src[1]<<8;
                if(bits>=3)v|=src[2]<<16;
                if(bits>=4)v|=unsigned(src[3])<<24;
                for(int i=0;i<4;i++){dst[i]=pal[v&mask];v>>=bits;}
                if(bits>4){
                    v|=unsigned(src[4])<<(32-4*bits);
                    if(bits>5)v|=unsigned(src[5])<<(40-4*bits);
                }
                for(int i=4;i<8;i++){dst[i]=pal[v&mask];v>>=bits;}
            }
        }
    }
    __attribute__((noinline)) void terrain(const Pack& pack) {
        int begin=left>>3,seam=left&7;
        bool same=previousAngle==angle&&previousColumn==begin;
        for(int ty=top>>3;ty<=(top+191)>>3;++ty) {
            auto slot=&cache[(ty&31)*32];
            auto row=&ring[(ty&31)*2048];
            // Within one tile column, only newly exposed rows, the seam
            // and cells previously touched by sprites need a lookup.
            unsigned mask=same&&ty>=firstRow&&ty<=lastRow?damage[ty&31]:~0u;
            if(seam)mask|=1u<<(begin&31);
            damage[ty&31]=0;
            while(mask){
                unsigned col=__builtin_ctz(mask);
                mask&=mask-1;
                int tx=begin+int((col-begin)&31);
                unsigned id=pack.tile(angle,tx,ty);
                if(slot[col]!=id) {
                    decode(pack,id,row+8*col,256);
                    slot[col]=id;
                    dirty[ty&31]|=1u<<col;
                }
                if(seam&&tx==begin) {
                    unsigned other=pack.tile(angle,tx+32,ty);
                    if(other!=id) {
                        alignas(4) Pixel tmp[64];
                        decode(pack,other,tmp,8);
                        for(int j=0;j<8;j++)for(int i=0;i<seam;i++)
                            row[8*col+j*256+i]=tmp[j*8+i];
                        slot[col]=~0u;
                        damage[ty&31]|=1u<<col;
                        dirty[ty&31]|=1u<<col;
                    }
                }
            }
        }
        previousAngle=angle;previousColumn=begin;
        firstRow=top>>3;lastRow=(top+191)>>3;
    }
    Pixel& touch(int x,int y) {
        unsigned row=(y&255)>>3,col=(x&255)>>3;
        unsigned& cell=cache[row*32+col];
        if(cell!=~0u){cell=~0u;dirty[row]|=1u<<col;damage[row]|=1u<<col;}
        return ring[(y&255)*256+(x&255)];
    }
    void plot(int x,int y,Pixel c){touch(x,y)=c;}
    void actor(const Travel& game,unsigned i) {
        if(game.gone(i))return;
        auto& p=game.pack;
        auto& a=game.actor(i);
        bool talking=int(i)==game.speaker;
        auto pr=game.basis();
        auto pos=game.position(i);
        int x=pr.x(pos), y=row(pos.y), z=pr.depth(pos);
        bool flip=game.flipped(i);
        if(a.kind==Decoration) {
            if(!pr.cosine||(!a.flags&&pr.cosine<0))return;
            flip=pr.cosine<0;
        }
        if(x<left-36||x>=left+292||y<top-36||y>=top+250)return;
        if(talking)flip=x>pr.x(game.player.pos);
        auto frames=&game.cel(i);
        auto pixels=reinterpret_cast<uint8_t*>(decoded);
        game.unpack(*frames,pixels);
        int w=frames->w;
        if(a.kind==Decoration)w=(w*(pr.cosine<0?-pr.cosine:pr.cosine)+2048)>>12;
        if(!w)return;
        x-=w/2;
        y-=a.kind==Decoration?frames->h/2:frames->h;
        int columns[64];
        for(int i=0;i<w;i++){
            int source=w==frames->w?i:(2*i+1)*frames->w/(2*w);
            columns[i]=flip?frames->w-1-source:source;
        }
        for(int j=0;j<frames->h;j++) {
            if(unsigned(y+j-top)>=192)continue;
            for(int i=0;i<w;i++) {
                if(unsigned(x+i-left)>=256)continue;
                Pixel c=p.actorColors[pixels[j*frames->w+columns[i]]];
                int d=a.kind==Decoration?z+pr.d((columns[i]-frames->w/2),0):z;
                if(c&&d+3>=depth(p,x+i,y+j))plot(x+i,y+j,shade(c,night));
            }
        }
    }
    void mill(const Pack& p,unsigned clock) {
        auto pr=(extra?*extra:p).axis[angle];
        int cy=row(p.hub.y);
        if(cy<top-46||cy>=top+238)return;
        unsigned frame=(clock%p.rotationPeriod)*MillSteps/p.rotationPeriod;
        int packet=(frame%(MillSteps/4))/(MillGroup/4);
        if(millGroup!=packet){
            millGroup=packet;
            p.load(p.mill[millGroup],*bank,MillBase);
        }
        auto src=bank->at<uint8_t>(p.rotor[frame]);
        auto colors=p.get<Pixel>(p.rotorPalette);
        int base=int(p.hub.x*Unit)-OriginX*Unit;
        while(*src!=255){
            int x=base+src[0]-48,y=cy+src[1]-48,z=src[2]-128,n=src[3];
            auto pixels=src+4;src=pixels+n;
            if(y+n<=top||y>=top+192)continue;
            int u=W/2+pr.u(x,z);
            if(unsigned(u-left)>=256)continue;
            int d=pr.d(x,z)+2;
            for(int j=0;j<n;j++)
                if(unsigned(y+j-top)<192&&d>=depth(p,u,y+j))
                    plot(u,y+j,shade(colors[pixels[j]],night));
        }
    }
    // A swinging door/sliding gate needs its old image while we decode
    // the opening behind it. These used to be two nested 8 KiB stack
    // frames, crossing the boundary of the ARM7 PCM ring. Store both
    // in the renderer union, which is idle while the glasses own VRAM.
    Pixel decoded[Change::Limit],panel[Change::Limit];
    static bool validChange(const Change& patch){
        unsigned n=unsigned(patch.w)*patch.h;
        return n&&n<=Change::Limit&&patch.pixels.bytes==n*sizeof(Pixel);
    }
    void change(const Pack& p,const Change& patch,int cx,int cy) {
        int x=cx+patch.left,y=cy+patch.top;
        if(!validChange(patch)||x+patch.w<=left||x>=left+256||y+patch.h<=top||y>=top+192)return;
        auto& b=patch.pixels;
        if(!packed::decode(p.get<uint8_t>(b.src),b.packed,reinterpret_cast<uint8_t*>(decoded),b.bytes))return;
        for(int j=0;j<patch.h;j++)for(int k=0;k<patch.w;k++){
            Pixel c=decoded[j*patch.w+k];
            if(c&&unsigned(x+k-left)<256&&unsigned(y+j-top)<192)
                plot(x+k,y+j,c==1?0:shade(c,night));
        }
    }
    void doorways(const Travel& game) {
        auto& p=game.art();
        for(int i=0;i<(game.flat()?PrologueHomes:Homes);i++){
            if((game.openDoors()&(1u<<i))||(game.player.clip==EnterDoor&&game.destination==i))
                change(p,p.doorsOpen[angle][i],W/2,Top*Unit);
            else if(game.player.clip==UnlockDoor&&game.destination==i&&game.player.timer>1){
                // Project the hinged panel into the authored closed/open
                // pair. The hinge turns through 90 degrees over 1.25 s.
                auto& patch=p.doorsOpen[angle][i];
                int x=W/2+patch.left,y=Top*Unit+patch.top;
                if(!validChange(patch)||x<left||x+patch.w>left+256||y<top||y+patch.h>top+192)continue;
                float swing=game.ease((game.player.timer-1)/1.25f);
                int width=int(patch.w*game.wave(64+int(64*swing))+.5f);
                for(int j=0;j<patch.h;j++)for(int k=0;k<patch.w;k++)
                    panel[j*patch.w+k]=ring[((y+j)&255)*256+((x+k)&255)];
                change(p,patch,W/2,Top*Unit);
                for(int j=0;j<patch.h;j++)for(int k=0;k<width;k++)
                    plot(x+k,y+j,panel[j*patch.w+k*patch.w/width]);
            }
        }
        if(game.gateOpen)change(p,p.gateOpen[angle],W/2,Top*Unit);
        else if(game.gateAge>59){
            auto patch=p.gateOpen[angle];
            int y=Top*Unit+patch.top,x=W/2+patch.left;
            if(validChange(patch)&&x>=left&&x+patch.w<=left+256&&y>=top&&y+patch.h<=top+192){
                int lift=int(64*game.ease((game.gateAge-59)/177.f));
                for(int j=0;j<patch.h;j++)for(int i=0;i<patch.w;i++)
                    panel[j*patch.w+i]=ring[((y+j)&255)*256+((x+i)&255)];
                change(p,patch,W/2,Top*Unit);
                for(int j=lift;j<patch.h;j++)for(int i=0;i<patch.w;i++)
                    plot(x+i,y+j-lift,panel[j*patch.w+i]);
            }
        }
        if(game.chests&1)change(p,p.lidOpen[angle],W/2,Top*Unit);
    }
    void fragments(const Travel& game) {
        auto pr=game.basis();
        Prize::draw(game,[&](Prize::Quad q,int normal){
            int x[4],y[4],z[4];
            int l=left+256,r=left-1,t=top+192,b=top-1;
            for(int j=0;j<4;j++) {
                auto p=q.v[j];
                int dx=p.x-OriginX*256,dz=p.z-OriginZ*256;
                x[j]=W*8+pr.u(dx,dz);y[j]=Top*256-p.y;z[j]=pr.d(dx,dz);
                if((x[j]>>4)<l)l=x[j]>>4;
                if((x[j]>>4)>r)r=x[j]>>4;
                if((y[j]>>4)<t)t=y[j]>>4;
                if((y[j]>>4)>b)b=y[j]>>4;
            }
            if(l<left)l=left;
            if(r>=left+256)r=left+255;
            if(t<top)t=top;
            if(b>=top+192)b=top+191;
            if(r<l||b<t)return;
            int ax=x[1]-x[0],ay=y[1]-y[0],bx=x[3]-x[0],by=y[3]-y[0];
            int det=ax*by-ay*bx;
            if(!det||det*normal>0)return;
            bool back=q.paper&&det<0;
            auto tex=game.pack.get<Pixel>(q.pixels)+(back?4096:0);
            for(int j=t;j<=b;j++)for(int i=l;i<=r;i++){
                int dx=i*16+8-x[0],dy=j*16+8-y[0];
                int u=dx*by-dy*bx,v=dy*ax-dx*ay;
                if(det>0?(u<0||u>=det||v<0||v>=det):(u>0||u<=det||v>0||v<=det))continue;
                int a=q.left+u*(q.right-q.left)/det,h=v*q.size/det;
                Pixel c=tex[h*q.size+(back?63-a:a)];
                int d=z[0]+(u*(z[1]-z[0])+v*(z[3]-z[0]))/det;
                if(c&&(d+32)/16>=depth(game.pack,i,j))plot(i,j,c);
            }
        });
    }
    void hero(const Travel& game) {
        auto& p=game.pack;auto& r=game.room();
        auto& g=game.player;
        auto a=g.animation(r);
        auto& cel=r.cel(a.clip,a.frame);
        auto f=cel.frame;
        auto src=gomez.pixels.data+cel.offset;
        auto data=reinterpret_cast<uint8_t*>(decoded);
        packed::decode(src+2,src[0]+256*src[1],data,f.w*f.h);
        int anchor=int(g.spriteAnchor(r,f)+.5f);
        auto axis=game.basis();
        Vec3 pos=game.heroOrigin();
        if(game.direction && game.direction!=2 && game.turnShift && game.screenPose()!=2*int(r.side)*Steps)
            footing::projectTurn(pos,r.side,game.turnShift);
        if(!game.direction)pos=footing::gripPlane(r,g,pos);
        int x=axis.x(pos)-(g.left?f.w-anchor:anchor);
        int y=row(pos.y)-f.h,z=axis.depth(pos)+9;
        for(int j=0;j<f.h;j++)for(int i=0;i<f.w;i++){
            int u=x+(g.left?f.w-1-i:i),v=y+j;
            Pixel ink=footing::layerInk(p.palette[data[j*f.w+i]],game.layerShade);
            if(ink&&unsigned(u-left)<256&&unsigned(v-top)<192){
                if(!game.door()&&z<depth(p,u,v)) {
                    // Preserve the wall texture underneath the silhouette.
                    Pixel base=ring[(v&255)*256+(u&255)];
                    if(base)ink=Pixel(0x8000|((base&0x7bde)>>1));
                }
                plot(u,v,ink);
            }
        }
    }
    #include "film.inc"
    // The terrain wraps and zooms independently of the indexed sky.
    // Read the actual backdrop at this pixel before blending a transparent
    // wire or adding the light of a trail. Only the current page is sampled.
    void shards(const Travel& game,const volatile uint8_t* back,const Pixel* palette){
        auto center=game.collectorPos();auto axis=game.basis();
        if(game.assembling)center.y+=.1f*sinf(game.collector.time*float(M_PI));
        reward::View camera{center,axis.cosine,axis.sine,
            {16*(axis.x(center)-left),16*(row(center.y)-top)}};
        const int scale=((1<<20)+step/2)/step;
        reward::draw(game,camera,game.room().zoom(),step,[&](int x,int y)->Pixel&{
            auto& dst=touch(left+x,top+y);
            if(!dst&&back){
                int sx=128+(((2*x-255)*scale)>>13);
                int sy=96+(((2*y-191)*scale)>>13);
                if(unsigned(sx)<256&&unsigned(sy)<192)dst=palette[back[sx+sy*256]];
            }
            return dst;
        });
    }
    void draw(const Travel& game,const SkyPage* sky=nullptr) {
        auto& p=game.pack;
        bank=&game.bank;
        angle=game.drawIndex();
        // An auxiliary atlas owns its local tile IDs. The same address
        // may be reused for a different angle on a 4 MiB machine.
        int token=game.extraView?game.extraPose+game.viewBand()*2*Angles:-1;
        if(pose!=token){
            loaded=previousAngle=-1;
            for(auto& id:cache)id=~0u;
        }
        pose=token;extra=game.extraView;
        step=game.viewStep();
        left=game.basis().x(game.player.pos)-128;
        top=row(game.player.pos.y)-96-32*step/256;
        if(game.outside){
            left=game.basis().x(game.followPos)-128;
            top=game.viewTop();
            if(game.dotScene()||game.scene==Travel::Delivery){
                step=256;
                left=game.basis().x(game.cameraPos)-128;
            }
            int light=SkyPage::light(game.sun);
            if(face||night!=light){clear();night=light;}
            pose=token;extra=game.extraView;
            terrain(game.art());
            if(game.tower())platforms(game);
            else {
                doorways(game);
                mill(p,game.clock);
            }
        } else {
            step=game.scaleStep(game.house.zoom()==5?175:212);
            night=0;inside(game);
            if(game.house.info.location==Parlor&&(game.chests&2))
                change(game.art(),game.art().lidOpen[Angles+angle],x0-face->left,y0-face->top);
        }
        fragments(game);
        for(unsigned i=0;i<game.people();i++)actor(game,i);
        if(game.flat()&&!game.mailRead)mail(game);
        if(game.flat()&&!game.looseKey)key(game);
        if(game.scene!=Travel::Delivery)hero(game);
        if(game.assembling||game.collector.flying||
           ((game.receivedBits()&7)&&game.collector.opacity()>0)){
            auto back=sky&&game.outside?
                reinterpret_cast<const volatile uint8_t*>(0x06020000+sky->page*65536):nullptr;
            shards(game,back,sky?sky->palette:nullptr);
        }
        if(game.flat()&&!game.vase.broken){
            auto pos=game.vase.pos;
            auto data=p.get<Pixel>(p.script.vasePixels);
            int x=game.basis().x(pos)-8,y=row(pos.y)-8,z=game.basis().depth(pos)+8;
            for(int j=0;j<16;j++)for(int i=0;i<16;i++,data++)
                if(*data&&unsigned(x+i-left)<256&&unsigned(y+j-top)<192&&
                   (game.player.carrying||z>=depth(p,x+i,y+j)))
                    plot(x+i,y+j,shade(*data,night));
        }
        if(game.dotScene()||game.preview.visible())companion(game,sky);
        if(game.scene==Travel::Gift&&game.age<84){
            // The first three ink rows of WithFez contain the original fez and tassel.
            auto& hat=game.room().cel(WithFez,0);
            auto src=gomez.pixels.data+hat.offset;
            auto texels=reinterpret_cast<uint8_t*>(decoded);
            int w=hat.frame.w,h=hat.frame.h;
            packed::decode(src+2,src[0]+256*src[1],texels,w*h);
            int x=game.basis().x(game.player.pos);
            int y=row(game.player.pos.y)-h-int((1-game.ease(game.age/84.f))*116);
            for(int j=1;j<=3;j++)for(int k=0;k<w;k++){
                Pixel c=p.palette[texels[j*w+k]];
                int u=x+(game.player.left?w/2-k:k-w/2),v=y+j;
                if(c&&unsigned(u-left)<256&&unsigned(v-top)<192)plot(u,v,c);
            }
        }
        if(game.toast&&!game.direction&&!game.door()){
            auto src=p.get<Pixel>(p.icons)+2048+256;
            int x=game.basis().x(game.player.pos)-4,y=row(game.player.pos.y)-30-int(130-game.toast)/10;
            for(int j=0;j<8;j++)for(int i=0;i<8;i++,src++)
                if(*src&&unsigned(y+j-top)<192&&unsigned(x+i-left)<256)plot(x+i,y+j,*src);
        }
    }
};
}
