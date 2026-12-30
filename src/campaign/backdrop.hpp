#pragma once
#include "world.hpp"
namespace campaign {
// Read on first use of the glasses. The side view keeps its previous
// transfer cost. Geometry, cached patterns and gameplay share no storage
// with this background while the 3D engine is drawing.
struct Backdrop {
    // Only needed while painting the panorama on entry. The 64-row
    // tail uses the first 32 KiB of the old side view. Read the packed
    // sky in the rest of that frame before it becomes face links.
    uint8_t* raw=nullptr;
    const SkyPlanes& header()const{return *reinterpret_cast<const SkyPlanes*>(raw);}
    void load(const Game& g,unsigned pos,unsigned bytes){
        if(!raw||bytes<256||bytes>SkyPlanes::Capacity||!fetch(pos,raw,bytes))fault(16);
        auto& m=header();
        if(m.count!=g.room().sky.count||m.count>8)fault(16);
        for(unsigned i=0;i<m.count;i++){
            const auto& l=m.layer[i];
            if(!(l.width==128||l.width==256||l.width==512)||!(l.height==128||l.height==256)||
               l.colors>256||l.palette+4u*l.colors>bytes||l.table+2u*(l.width/8)*(l.height/8)>bytes)
                fault(16);
            const auto map=reinterpret_cast<const uint16_t*>(raw+l.table);
            for(unsigned k=0;k<unsigned(l.width/8)*(l.height/8);k++)
                if(map[k]<256?map[k]>=l.colors:map[k]+(l.wide?64u:32u)>bytes)fault(16);
        }
    }
    static int rounded(float v){return int(v+(v>=0?.5f:-.5f));}
    static unsigned expand(unsigned c){return (c|(c<<16))&0x03e07c1f;}
    // Blend in parallel in the two halves of a 32-bit word.
    static Pixel blend(Pixel bg,Pixel ink,unsigned a){
        if(a>=32)return ink;
        unsigned v=(expand(bg)*(32-a)+expand(ink)*a)>>5;
        v&=0x03e07c1f;
        return Pixel(0x8000|v|(v>>16));
    }
    void layer(Pixel* dst,const SkyChunk& l,float u,float v,float width,float height,
               bool tiled,int opacity,unsigned tint,int first,int rows,uint32_t* cover)const{
        auto pixels=reinterpret_cast<const uint32_t*>(raw+l.palette);
        auto cells=reinterpret_cast<const uint16_t*>(raw+l.table);
        Pixel palette[256];
        unsigned alpha[256];
        for(unsigned i=0;i<l.colors;i++){
            unsigned c=pixels[i];
            alpha[i]=(((c&255)*opacity+127)/255);
            int r=((c>>24)*((tint>>16)&255)+127)/255;
            int g=(((c>>16)&255)*((tint>>8)&255)+127)/255;
            int b=(((c>>8)&255)*(tint&255)+127)/255;
            palette[i]=0x8000|(r>>3)|((g>>3)<<5)|((b>>3)<<10);
        }
        // Split each output row at tile edges once. The U coordinate runs
        // right to left on the inside of the skybox, including at the seam.
        int tx[256],ends[256];
        const int dx=rounded(65536*l.width/width);
        int sx=rounded((1-u)*65536*l.width)+(255*dx)/2;
        for(int x=0;x<256;x++,sx-=dx)tx[x]=(sx>>16)&(l.width-1);
        for(int x=255;x>=0;--x)ends[x]=(x<255&&tx[x]/8==tx[x+1]/8)?ends[x+1]:x+1;
        const int dy=rounded(65536*l.height/height);
        int sy=rounded(v*65536*l.height)+(2*first+1)*dy/2;
        for(int y=0;y<rows;y++,sy+=dy){
            int t=sy>>16;
            if(tiled)t&=l.height-1;
            else if(t<0)t=0;else if(t>=l.height)t=l.height-1;
            auto row=cells+(t>>3)*(l.width>>3);
            Pixel* out=dst+y*256;
            auto put=[&](int x,unsigned k){
                unsigned a=alpha[k];
                out[x]=blend(out[x],palette[k],a);
                if(cover){
                    auto& bits=cover[y*16+(x>>4)];
                    int shift=(x&15)*2;
                    unsigned old=(bits>>shift)&3;
                    unsigned next=old+(((3-old)*a+16)>>5);
                    bits=(bits&~(3u<<shift))|(next<<shift);
                }
            };
            for(int x=0;x<256;){
                int end=ends[x];
                unsigned id=row[tx[x]>>3];
                if(!id){x=end;continue;}
                if(id<256){
                    for(;x<end;++x)put(x,id);
                    continue;
                }
                const uint8_t* tex=raw+id+(t&7)*(l.wide?8:4);
                for(;x<end;x++){
                    int col=tx[x]&7;
                    unsigned k=l.wide?tex[col]:((tex[col>>1]>>((col&1)*4))&15);
                    if(k&&alpha[k])put(x,k);
                }
            }
        }
    }
    // While looking, gameplay and wind are paused. Store a full period
    // of the painted background in the DS affine bitmap. Only the origin
    // and scale then change when the player turns their head.
    int stepX=0,stepY=0;
    float period=0,vertical=0;
    void size(const Game& g){
        auto& r=g.room();auto& m=header();
        float w=0,h=0;
        for(unsigned j=0;j<r.info.sprites;j++){
            const auto& s=r.sprites[j];if(s.type!=SkyLayer)continue;
            if(s.id>=m.count)fault(16);
            auto& l=m.layer[s.id];
            w=fmaxf(w,fmaxf(s.pos.x,l.width/16.f));h=fmaxf(h,fmaxf(s.pos.y,l.height/16.f));
        }
        period=w*g.pixelsPerUnit()*.8f;
        // Outside a tiled sky the entire pitch range must be clamped
        // inside the bitmap so the bottom never wraps to the top.
        vertical=r.sky.tiled()?h*g.pixelsPerUnit()*.8f:464.f;
        if(period<=0||vertical<=0)fault(16);
        stepX=rounded(65536.f/period);stepY=rounded(65536.f/vertical);
    }
    void draw(Pixel* dst,const Game& g,float co,float si,const SkyAsset& sky,
              int first,int rows,uint32_t* cover){
        auto& r=g.room();auto& h=r.sky;auto& m=header();
        if(g.location==IndustrialCity&&g.air.flash)return;
        unsigned hour=unsigned(g.sun.hour*256)%(24*256);
        unsigned a=hour>>8,b=(a+1)%24,f=hour&255;
        float scale=g.pixelsPerUnit()*.8f;
        float face=g.drawAngle();
        float x=h.continuous()?(g.camera.x-.5f*r.info.width)*co-
                                (g.camera.z-.5f*r.info.depth)*si:g.skySide;
        float y=g.camera.y-.5f*r.info.height;
        for(unsigned j=0;j<r.info.sprites;j++){
            const auto& s=r.sprites[j];if(s.type!=SkyLayer)continue;
            const auto& l=m.layer[s.id];
            float k=m.count>1?float(s.id)/(m.count-1):0,row=h.tiled()?k:k-.5f;
            float w=fmaxf(s.pos.x,l.width/16.f),height=fmaxf(s.pos.y,l.height/16.f);
            float turn=-(face+1)*.25f;
            if(g.location==AreaTelescope&&s.id<4)
                turn-=g.machines.poses[unsigned(r.sprites[r.eyepiece].dx)].angle.y*.15915494309f;
            float u=h.baseX+(h.continuous()?0:turn)+(h.scrollX+h.stepX*k)*x/s.pos.x-
                    (h.windDistance+h.windParallax*k)*g.skyWind;
            float v=h.baseHeight+h.spacing*row-(h.scrollY+h.stepY*row)*y/s.pos.y;
            u=u*s.pos.x/w;
            v=v*s.pos.y/height;
            u-=floorf(u);
            if(h.tiled())v-=floorf(v);
            if(v< -2.f)v=-2.f;
            if(v>3.f)v=3.f;
            unsigned tint=0;
            int fog=rounded(s.dz*256);
            for(int shift=0;shift<=16;shift+=8){
                auto at=[&](unsigned i){
                    unsigned c=(m.tint[i]>>shift)&255,d=(sky.color[i][4]>>shift)&255;
                    return (c*(256-fog)+d*fog+128)>>8;
                };
                tint|=((at(a)*(256-f)+at(b)*f+128)>>8)<<shift;
            }
            float px=256.f/period,py=256.f/vertical;
            layer(dst,l,u,v,w*scale*px,height*scale*py,h.tiled(),rounded(s.dx*32),tint,first,rows,cover);
        }
    }
};
}

