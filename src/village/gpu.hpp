#pragma once
#include "camera.hpp"
#include "prizes.hpp"

namespace village {
struct Gpu {
#ifdef FEZ_SYNC_PROBE
    static inline unsigned vertexCount;
#endif
    static void idle() {
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
        Interval wait(elapsedFrame.gpu);
#endif
        while(IO32(0x04000600)&(1u<<27)){}
    }
    static void upload(unsigned target,const Stage& src,unsigned words) {
#ifdef FEZ_SYNC_PROBE
        // BlocksDS uses a write-back cache. The game itself uses
        // write-through and needs no cache maintenance before DMA.
        prepare_dma(src.bytes,words*4);
#endif
        IO32(0x040000d4)=reinterpret_cast<unsigned>(src.bytes);
        IO32(0x040000d8)=target;
        IO32(0x040000dc)=0x84000000|words;
        while(IO32(0x040000dc)&0x80000000u){}
    }
    static void palette(Travel& g){
        auto image=[&](unsigned address,unsigned src,unsigned bytes){
            auto c=g.pack.get<Pixel>(src);
            for(unsigned i=0;i<bytes/2;i++)IO16(0x06860000+address-131072+2*i)=c[i];
        };
        image(GoldTex,g.pack.goldFaces,262144-GoldTex);
        if(g.rewardVisible())image(AntiTex,g.pack.antiFaces,GoldTex-AntiTex);
        if(g.paperVisible())image(PaperTex,g.pack.pagesOfMap,AntiTex-PaperTex);
        for(unsigned i=0;i<256;i++)IO16(0x0688fe00+2*i)=g.pack.actorColors[i];
    }
    static unsigned residents(Travel& g,Geometry& geo){
        unsigned start=g.outside?OutdoorBytes:IndoorBytes,tex=start;
        geo.people=0;
        for(unsigned i=0;i<g.people();i++){
            if(g.gone(i))continue;
            auto& frame=g.cel(i);
            unsigned width=frame.w<=16?16:frame.w<=32?32:64,height=frame.h<=16?16:32;
            uint8_t bytes[2048];
            g.unpack(frame,bytes);
            auto image=g.bank.bytes+ActorBuffer+(tex-start);
            // The last column/row can be sampled at grazing angles. Never
            // expose pixels from the previous sprite in the rounded texture.
            if(width!=frame.w||height!=frame.h)memset(image,0,width*height);
            for(unsigned y=0;y<frame.h;y++)memcpy(image+y*width,bytes+y*frame.w,frame.w);
            auto pos=g.position(i);
            auto& a=g.actor(i);
            auto& b=geo.figures[geo.people++];
            bool fixed=a.kind==Decoration;
            b={int(pos.x*256),int(pos.y*256),int(pos.z*256),tex,frame.w,frame.h,
               fixed,g.flipped(i),fixed&&!a.flags};
            if(b.fixed)b.y-=frame.h*8;
            tex+=width*height;
        }
        return tex-start;
    }
    static void showResidents(const Travel& g,unsigned size){
        if(!size)return;
        // The 3D engine samples bank D during active scan. Copy only
        // between frames, and never remap its neighbouring terrain bank.
        IO8(0x04000243)=0x80;
        IO32(0x040000d4)=reinterpret_cast<unsigned>(g.bank.bytes+ActorBuffer);
        IO32(0x040000d8)=0x06860000+(g.outside?OutdoorBytes:IndoorBytes)-131072;
        IO32(0x040000dc)=0x84000000|(size/4);
        while(IO32(0x040000dc)&0x80000000u){}
        IO8(0x04000243)=0x8b;
    }
    static void start(Travel& g,Geometry& geo){
        auto& p=g.pack;
        auto& s=p.scenes[g.outside?0:g.visit+1];
        // Freeze physics while Stage is borrowed for texture unpacking.
        // Bank B keeps the last frame. C holds the map.
        IO16(0x04000304)=0x820f;
        IO32(0x04000000)=0x10805;
        idle();
        IO8(0x04000240)=0x80;IO8(0x04000243)=0x80;IO8(0x04000244)=0x80;
        geo.load(g,g.bank);
        p.load(s.bitmap,g.bank);
        upload(0x06800000,g.bank,32768);
#ifdef FEZ_SYNC_PROBE
        prepare_dma(g.bank.bytes+131072,131072);
#endif
        IO32(0x040000d4)=reinterpret_cast<unsigned>(g.bank.bytes+131072);
        IO32(0x040000d8)=0x06860000;
        // The extra opaque bounds stay in Stage, never in the actor slot.
        unsigned textureBytes=g.outside?OutdoorBytes:IndoorBytes;
        IO32(0x040000dc)=0x84000000|((textureBytes-131072)/4);
        while(IO32(0x040000dc)&0x80000000u){}
        geo.trim(Lens(p,g.look),g.bank);
        p.load(s.palettes,g.bank);
        upload(0x06880000,g.bank,s.palettes.bytes/4);
#ifdef FEZ_LAUNCHER
        IO8(0x04000248)=0x80;IO8(0x04000249)=0x80;
#endif
        p.load(g.outside?p.field:g.interior().data,g.bank);
        if(g.tower())g.world.movePlatforms(g.motionClock*Tick);
        palette(g);
        IO8(0x04000240)=0x83;IO8(0x04000243)=0x8b;IO8(0x04000244)=0x83;
        IO16(0x04000060)=1;
        IO32(0x04000350)=g.outside?0:0x001f0400;
        IO16(0x04000354)=0x7fff;
        IO32(0x04000580)=0xbfff0000;
        IO32(0x04000440)=1;IO32(0x04000454)=0;
        IO16(0x04000008)=0;
    }
    static void stop(bool outside){
        idle();blank();
        IO32(0x04000000)=outside?0x10405:0x10805;
        IO8(0x04000240)=0x81;IO8(0x04000243)=0x80;IO8(0x04000244)=0;
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("O2")))
#endif
    static void strips(const int* p,int axis,int u,int v,int size,bool mirror,
                       const glasses::TileBounds& crop,const uint8_t* spans){
        auto pair=[](int a,int b){return uint16_t(a)|(unsigned(b)<<16);};
        int x=p[0],y=p[1],z=p[2];
        int scale=size==256?1:2,step=16*scale;
        int begin=axis==2?crop.u0:crop.v0,end=axis==2?crop.u1:crop.v1;
        int edge=-128+begin*scale;
        int low=axis==2?crop.v0:crop.u0,high=axis==2?crop.v1:crop.u1;
        for(int i=begin+8;i<end;i+=16,edge+=step){
            if(spans){
                unsigned mask=spans[i>>4];
                if(mask==255)continue;
                low=16*(mask&15);high=size-16*(mask>>4);
            }
            int lo=y-128+low*scale,hi=y-128+high*scale;
            if(axis==2){
                int left=x+edge,right=left+step;
                int col=u+(mirror?size-i:i);
                IO32(0x04000488)=pair(col,v+low+1);
                IO32(0x0400048c)=pair(left,lo);IO32(0x0400048c)=uint16_t(z);
                IO32(0x04000494)=pair(right,lo);
                IO32(0x04000488)=pair(col,v+high-1);
                IO32(0x04000494)=pair(right,hi);
                IO32(0x04000494)=pair(left,hi);
            }else{
                int left=z+edge,right=left+step;
                int bottom=u+(mirror?size-low-1:low+1),top=u+(mirror?size-high+1:high-1);
                IO32(0x04000488)=pair(bottom,v+i);
                IO32(0x0400048c)=pair(x,lo);IO32(0x0400048c)=uint16_t(left);
                IO32(0x04000488)=pair(top,v+i);
                IO32(0x0400049c)=pair(hi,left);
                IO32(0x0400049c)=pair(hi,right);
                IO32(0x04000488)=pair(bottom,v+i);
                IO32(0x0400049c)=pair(lo,right);
            }
        }
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((optimize("O3")))
#endif
    static void render(Geometry& geo,Geometry::Visibility& visibility,const Travel& game,const Lens& view,unsigned tint){
        geo.select(view,game.look,visibility);
        idle();
        int transform[16];view.matrix(transform);
        IO32(0x04000440)=0;
        for(int x:transform)IO32(0x04000458)=x;
        IO32(0x040004a4)=(31<<16)|0xc0|(1<<12);
        constexpr unsigned Atlas=(6<<20)|(7<<23)|(1<<29);
        constexpr unsigned Four=Atlas|(3<<26);
        if(!geo.tiled)IO32(0x040004a8)=Four;
        IO32(0x04000480)=tint;
        unsigned spare=geo.remaining();
        geo.draw([&](const Square& q){
            unsigned axis=q.material&3;
            int u=(q.uv&63)*128,v=((q.uv>>6)&127)*128;
            int size=q.uv&Square::Full?256:128;
            int p[3];
            Geometry::center(q,p);p[1]+=geo.altitude(&q-geo.faces);
            unsigned edges=geo.margins(q);
            glasses::TileBounds crop(edges,size);
            bool split=Geometry::columns(q,p,view,spare,edges);
            for(int& v:p)v*=16;
            int a=(axis+1)%3,b=(axis+2)%3;
            // Static terrain shares exact edges with the adjacent sides.
            // Paint and stone were already merged in the exporter.
            // A 4-colour texture addresses 8-byte palettes. The same
            // physical slot is addressed in 16-byte units at 4 bpp.
            bool narrow=geo.narrow(q);
            if(geo.tiled){
                unsigned dims=size==256?(1<<20)|(1<<23):0;
                IO32(0x040004a8)=(geo.offset(q)>>3)|dims|((narrow?2:3)<<26)|(1<<29);
                u=v=0;
            }
            IO32(0x040004ac)=((q.material&Square::Palette)>>2)*(narrow?4:2);
            IO32(0x04000500)=1;
            if(split){
                for(int k=0;k<3;++k)p[k]-=view.pos[k]*16;
                strips(p,axis,u,v,size,q.material&Square::Mirror,crop,geo.strip(q));
                IO32(0x04000504)=0;
                return;
            }
            if(!(q.uv&Square::Rotor)&&(!geo.opened||!(q.uv&Square::Cover))){
                // Fixed quads need a full XYZ only for the first vertex.
                // The tile has no repeat bits. Preserve exact edge UVs to
                // avoid moving a transparent transition by one LCD pixel.
                int x=p[0]-view.pos[0]*16,y=p[1]-view.pos[1]*16,z=p[2]-view.pos[2]*16;
                unsigned inset=geo.tiled?0:1;
                int scale=size==256?1:2;
                int loU=crop.u0*scale-128,hiU=crop.u1*scale-128;
                int loV=crop.v0*scale-128,hiV=crop.v1*scale-128;
                unsigned l=u+crop.u0+inset,r=u+crop.u1-inset;
                unsigned top=(v+crop.v0+inset)<<16,bottom=(v+crop.v1-inset)<<16;
                if(q.material&Square::Mirror){l=u+size-crop.u0-inset;r=u+size-crop.u1+inset;}
                auto pair=[](int a,int b){return uint16_t(a)|(unsigned(b)<<16);};
                IO32(0x04000488)=l|top;
                if(axis==2){
                    IO32(0x0400048c)=pair(x+loU,y+loV);IO32(0x0400048c)=uint16_t(z);
                    IO32(0x04000488)=r|top;IO32(0x04000494)=pair(x+hiU,y+loV);
                    IO32(0x04000488)=r|bottom;IO32(0x04000494)=pair(x+hiU,y+hiV);
                    IO32(0x04000488)=l|bottom;IO32(0x04000494)=pair(x+loU,y+hiV);
                }else if(!axis){
                    IO32(0x0400048c)=pair(x,y+loU);IO32(0x0400048c)=uint16_t(z+loV);
                    IO32(0x04000488)=r|top;IO32(0x0400049c)=pair(y+hiU,z+loV);
                    IO32(0x04000488)=r|bottom;IO32(0x0400049c)=pair(y+hiU,z+hiV);
                    IO32(0x04000488)=l|bottom;IO32(0x0400049c)=pair(y+loU,z+hiV);
                }else{
                    IO32(0x0400048c)=pair(x+loV,y);IO32(0x0400048c)=uint16_t(z+loU);
                    IO32(0x04000488)=r|top;IO32(0x04000498)=pair(x+loV,z+hiU);
                    IO32(0x04000488)=r|bottom;IO32(0x04000498)=pair(x+hiV,z+hiU);
                    IO32(0x04000488)=l|bottom;IO32(0x04000498)=pair(x+hiV,z+loU);
                }
            }else{
                crop.moving(size);
                int scale=size==256?1:2;
                for(int j=0;j<4;j++){
                    int x=(j==1||j==2)?crop.u1:crop.u0,y=j>=2?crop.v1:crop.v0;
                    int t[3]={p[0],p[1],p[2]};
                    t[a]+=x*scale-128;t[b]+=y*scale-128;
                    geo.transform(q,t);
                    for(int k=0;k<3;k++)t[k]-=view.pos[k]*16;
                    int tx=crop.movingUV((q.material&Square::Mirror)?size-x:x,size);
                    IO32(0x04000488)=(u+tx)|((v+crop.movingUV(y,size))<<16);
                    IO32(0x0400048c)=uint16_t(t[0])|(unsigned(t[1])<<16);
                    IO32(0x0400048c)=uint16_t(t[2]);
                }
            }
            IO32(0x04000504)=0;
        },&visibility);
        IO32(0x040004ac)=0xfe00/16;
        for(unsigned i=0;i<geo.people;i++){
            const auto& a=geo.figures[i];
            if(a.single&&view.pos[2]*16<=a.z)continue;
            IO32(0x040004a8)=(a.address>>3)|((a.w<=16?1:a.w<=32?2:3)<<20)|((a.h<=16?1:2)<<23)|(4<<26)|(1<<29);
            IO32(0x04000500)=1;
            for(int j=0;j<4;j++){
                bool right=(j==1||j==2),bottom=j>=2;
                int dx=(right?8:-8)*a.w;
                int x=a.x-view.pos[0]*16+(a.fixed?dx:(dx*view.side.cosine>>12));
                int y=a.y-view.pos[1]*16+(bottom?0:16*a.h);
                int z=a.z-view.pos[2]*16-(a.fixed?0:(dx*view.side.sine>>12));
                int u=right!=a.flip?a.w*16-1:1,v=bottom?a.h*16-1:1;
                IO32(0x04000488)=u|(v<<16);
                IO32(0x0400048c)=uint16_t(x)|(unsigned(y)<<16);
                IO32(0x0400048c)=uint16_t(z);
            }
            IO32(0x04000504)=0;
        }
        IO32(0x04000480)=0x7fff;
        Prize::draw(game,[&](const Prize::Quad& q,int){
            auto& p=game.pack;
            unsigned address=q.paper?PaperTex:q.size==8?GoldTex+(q.pixels-p.goldFaces):AntiTex+(q.pixels-p.antiFaces);
            unsigned shift=q.size==64?3:q.size==16?1:0;
            bool back=false;
            if(q.paper){
                auto a=q.v[0],b=q.v[1],c=q.v[3];
                int x=b.x-a.x,y=b.y-a.y,z=b.z-a.z,u=c.x-a.x,v=c.y-a.y,w=c.z-a.z;
                back=(y*w-z*v)*(view.pos[0]*16-a.x)+(z*u-x*w)*(view.pos[1]*16-a.y)+
                     (x*v-y*u)*(view.pos[2]*16-a.z)>0;
                if(back)address+=8192;
            }
            IO32(0x040004a8)=(address>>3)|(shift<<20)|(shift<<23)|(7<<26);
            IO32(0x04000500)=1;
            for(int j=0;j<4;j++){
                auto point=q.v[j];
                int u=j==1||j==2?q.right*16-1:q.left*16+1;
                int v=j>=2?q.size*16-1:1;
                if(back)u=q.size*16-u;
                IO32(0x04000488)=u|(v<<16);
                IO32(0x0400048c)=uint16_t(point.x-view.pos[0]*16)|(unsigned(point.y-view.pos[1]*16)<<16);
                IO32(0x0400048c)=uint16_t(point.z-view.pos[2]*16);
            }
            IO32(0x04000504)=0;
        });
#ifdef FEZ_SYNC_PROBE
        // At VBlank the geometry lists have already switched. Sample the
        // finished list before SWAP_BUFFERS unlocks the empty one.
        idle();
        vertexCount=(IO32(0x04000604)>>16)&8191;
#endif
        // W depth preserves the separation of distant decals during turns.
        IO32(0x04000540)=2;
    }
};
}
