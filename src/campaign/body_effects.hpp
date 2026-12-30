#pragma once
#include "world.hpp"

namespace campaign {
// The centre of the donor's view is the player's eye target even when
// the perspective camera has moved a tenth of a block away from it.
// Reject the same distant effects as drawEnvironment in that space.
struct EffectBounds {
    int width,height;
    static int fixed(float x){return int(x*256+(x<0?-.5f:.5f));}
    void prepare(const Game& g){
        auto scale=g.pixelsPerUnit();
        width=fixed(200/scale);height=fixed(120/scale);
    }
    bool visible(int x,int y,int z,int c,int s,int w,int h)const{
        int u=x*c-z*s;
        return u>=-(width+w)*4096&&u<=(width+w)*4096&&
               y>=-height-h&&y<=height+h;
    }
};

// The two unlit squares in environment.inc follow the live eye offset.
// Distances here use the same 1/256 world units as the perspective mesh.
struct WatcherEyes {
    static constexpr int Front=136,Drop=24,Spread=72,Radius=8;
    static constexpr Pixel Color=0x81ff;
    struct Pair {int16_t x,y,z,dx,dz;};
    Pair pair[8];
    unsigned count;
    EffectBounds bounds;
    template<class Show>static void each(const Game& g,Show show){
        if(!bank.watching||g.fade>=1)return;
        auto& room=g.room();
        for(unsigned j=0;j<room.bodyCount;++j){
            auto& b=room.bodies[j];if(b.actor!=Watcher)continue;
            const auto& m=g.machines.poses[j];
            if(m.hidden)continue;
            auto p=m.center(b);
            show(p,Vec3{p.x+m.eyeOffset.x,p.y+m.eyeOffset.y,p.z+m.eyeOffset.z});
        }
    }
    static int rotate(int along,int forward,int c,int s){
        return (along*c+forward*s+2048)>>12;
    }
    void load(const Game& g,const int* eye){
        count=0;if(!bank.watching)return;
        bounds.prepare(g);
        Vec3 center=g.sightPoint();
        each(g,[&](Vec3 block,Vec3 pupil){
            const auto fixed=EffectBounds::fixed;
            int x=fixed(pupil.x)-16*eye[0],z=fixed(pupil.z)-16*eye[2];
            int y=fixed(pupil.y)-16*eye[1]-Drop;
            if(unsigned(x+32512)>65024||unsigned(z+32512)>65024||
               fabsf(block.y-center.y)>10+bounds.height/256.f)return;
            if(count>=sizeof pair/sizeof pair[0])fault(13);
            pair[count++]={int16_t(x),int16_t(y),int16_t(z),
                           int16_t(fixed(block.x-center.x)),int16_t(fixed(block.z-center.z))};
        });
    }
    template<class Emit>void draw(int c,int s,Emit emit)const{
        for(unsigned j=0;j<count;++j){
            const auto& q=pair[j];
            if(!bounds.visible(q.dx,0,q.dz,c,s,6*256,0))continue;
            for(int side=-1;side<=1;side+=2)for(int i=0;i<4;i++){
                int along=side*Spread+(i==1||i==2?Radius:-Radius);
                int y=q.y+(i<2?Radius:-Radius);
                int x=q.x+rotate(along,Front,c,s);
                int z=q.z+rotate(Front,-along,c,s);
                emit(x,y,z);
            }
        }
    }
};

// The room owns both clips. Fuse times, chain reactions and the height
// of the moving platform come from the original mechanism simulation.
struct BodyEffects {
    template<class Jet,class Burst>static void each(const Game& g,Jet jet,Burst burst){
        if(g.fade>=1)return;
        auto& room=g.room();
        const auto* water=bank.geyser;
        const auto* spark=bank.explosion;
        if(!water&&!spark)return;
        unsigned head=0,stream=0;
        if(water){
            auto frame=[&](unsigned clip){
                return room.clips[clip].begin+room.atTime(clip,g.elapsed);
            };
            head=frame(water->idle);stream=frame(water->walk);
        }
        for(unsigned j=0;j<room.bodyCount;++j){
            auto& b=room.bodies[j];auto& m=g.machines.poses[j];
            if(b.actor==Geyser&&water&&m.time){
                auto p=m.center(b);
                float span=(p.y-1)-(room.water-.5f);
                if(span>0)jet(p,head,stream,span);
            }
            // A detonated bomb is already hidden. Its effect still runs
            // on the hidden body, and also on each breakable it triggers.
            if(spark&&m.blast>=0&&m.blast<room.length(spark->idle)){
                auto id=room.clips[spark->idle].begin+room.atTime(spark->idle,m.blast);
                burst(m.center(b),id,room.clips[spark->walk].begin,
                      j&3,1-m.blast/room.length(spark->idle));
            }
        }
    }
    static void turn(unsigned rotation,int size,int& x,int& y){
        if(rotation&1){int u=x;x=size-y;y=u;}
        if(rotation&2){x=size-x;y=size-y;}
    }
    // The donor modulates the glow by ABGR 0x4080ff before adding it.
    static Pixel light(Pixel base,Pixel flare,unsigned opacity){
        int r=(base&31)+(((flare&31)*opacity+16)>>5);
        int g=((base>>5)&31)+((((flare>>5)&31)*opacity+32)>>6);
        int b=((base>>10)&31)+((((flare>>10)&31)*opacity+64)>>7);
        return 0x8000|(r>31?31:r)|((g>31?31:g)<<5)|((b>31?31:b)<<10);
    }
};

// A 64x64 glow is always magnified by 3:2 in the regular view. Map
// those samples once. The conversion retains every colour in the atlas,
// and only the 32 opacity steps used by the original RGB555 compositor.
struct Flare {
    static constexpr unsigned Colors=128;
    unsigned stamp=~0u;
    bool valid=false;
    uint8_t sample[96][96];
    uint8_t first[96],last[96];
    unsigned tint[33][Colors],count;
    Pixel palette[Colors];
    // Red and blue have five spare bits between them. Place green
    // above both, so that each channel produces an independent carry.
    static unsigned expand(unsigned c){
        return (c&0x7c1fu)|((c&0x3e0u)<<15);
    }
    static Pixel add(unsigned base,unsigned color){
        unsigned sum=expand(base)+color;
        unsigned hot=sum&0x02008020;
        sum|=hot-(hot>>5);
        return 0x8000|(sum&0x7c1f)|((sum>>15)&0x3e0);
    }
    __attribute__((noinline)) void prepare(unsigned offset,const Pixel* ink){
        stamp=offset;valid=false;
        uint8_t lookup[512];
        memset(lookup,255,sizeof lookup);
        count=0;
        for(int y=0;y<96;++y){
            int v=(2*y+1)/3;
            auto out=sample[y];
            if(y&&v==(2*y-1)/3){
                memcpy(out,sample[y-1],96);
                first[y]=first[y-1];last[y]=last[y-1];
                continue;
            }
            int l=96,r=0;
            for(int x=0;x<96;++x){
                Pixel value=ink[v*64+(2*x+1)/3]&32767;
                unsigned h=(value*2654435761u)>>23;
                while(lookup[h]!=255&&palette[lookup[h]]!=value)h=(h+1)&511;
                if(lookup[h]==255){
                    if(count>=Colors)return;
                    palette[count]=value;lookup[h]=count++;
                }
                out[x]=lookup[h];
                if(value){if(l==96)l=x;r=x+1;}
            }
            first[y]=l;last[y]=r;
        }
        for(unsigned t=1;t<=32;++t)
            for(unsigned k=0;k<count;++k)
                tint[t][k]=expand(BodyEffects::light(0,palette[k],t));
        valid=true;
    }
    struct Flash {int x,y,d;uint16_t frame;uint8_t turn,alpha;};
    struct Pool {
        int x,y,d,amount;
        void push(const Flash& q){
            x+=q.x*q.alpha;y+=q.y*q.alpha;
            if(!amount||q.d>d)d=q.d;
            amount+=q.alpha;
        }
        bool close(const Flash& q)const{
            int u=(x-q.x*amount)/amount,v=(y-q.y*amount)/amount;
            return u*u+v*v<44*44;
        }
        int cx()const{return x/amount;}
        int cy()const{return y/amount;}
    };
    void draw(Pixel* pixels,const int16_t* depth,int l,int top,int d,
              int x0,int x1,int y0,int y1,unsigned alpha)const{
        unsigned combined[Colors];
        const unsigned* colors=combined;
        if(alpha>32){
            for(unsigned k=0;k<count;++k)
                combined[k]=expand(BodyEffects::light(0,palette[k],alpha));
        }else colors=tint[alpha];
        for(int y=y0;y<y1;++y){
            int a=first[y]>x0?first[y]:x0;
            int b=last[y]<x1?last[y]:x1;
            if(a>=b)continue;
            unsigned k=(top+y)*256+l+a;
            auto idx=sample[y];
            for(int x=a;x<b;++x,++k){
                if(depth[k]>d)continue;
                unsigned ink=colors[idx[x]];
                if(ink)pixels[k]=add(pixels[k],ink);
            }
        }
    }
};

// There can be a chain of breakable blocks. One short record per body
// is enough, independent of how many copies of a texture are visible.
struct FrozenEffects {
    struct Instance {
        int16_t x,y,z,span; // in units of 1/256; a positive span denotes water
        uint8_t main,second,turn,opacity;
    };
    Instance list[256];
    unsigned count,planes;
    int offset[3];
    EffectBounds bounds;
    template<class Image>void load(const Game& g,const int* eye,Image image){
        count=planes=0;
        if(!bank.geyser&&!bank.explosion)return;
        bounds.prepare(g);
        Vec3 h=g.sightPoint();
        auto fixed=EffectBounds::fixed;
        offset[0]=fixed(h.x)-16*eye[0];offset[1]=fixed(h.y)-16*eye[1];offset[2]=fixed(h.z)-16*eye[2];
        auto put=[&](Vec3 p,unsigned a,unsigned b,int span,unsigned turn,float alpha){
            int x=fixed(p.x)-16*eye[0],z=fixed(p.z)-16*eye[2],y=fixed(p.y)-16*eye[1];
            if(unsigned(x+31744)>63488||unsigned(z+31744)>63488||
               outside(y-offset[1],bounds.height+10*256))return;
            if(count>=256||span>32767||y-256-span< -32768)fault(13);
            auto first=image(a,false),second=image(b,!span);
            list[count++]={int16_t(x),int16_t(y),int16_t(z),int16_t(span),
                           uint8_t(first),uint8_t(second),uint8_t(turn),uint8_t(alpha*31+.5f)};
            planes+=span?3:2;
        };
        BodyEffects::each(g,[&](Vec3 p,unsigned head,unsigned flow,float height){
            int span=fixed(p.y-1)-fixed(g.room().water-.5f);
            if(height>0&&span>0)put(p,head,flow,span,0,1);
        },[&](Vec3 p,unsigned body,unsigned flare,unsigned rotation,float strength){
            put(p,body,flare,0,rotation,strength);
        });
    }
    static bool outside(int v,int d){return v< -d||v>d;}
    // Emit only the visible stretch, including the fractional last cell.
    // 1/256 of a block is also one hardware texture coordinate unit.
    template<class Emit>void draw(int c,int s,Emit emit)const{
        for(unsigned j=0;j<count;++j){
            auto& p=list[j];
            int x=p.x-offset[0],y=p.y-offset[1],z=p.z-offset[2];
            if(!bounds.visible(x,y,z,c,s,6*256,10*256))continue;
            auto side=[&](int along,int forward){return WatcherEyes::rotate(along,forward,c,s);};
            auto across=[&](int half){return side(half,0);};
            auto away=[&](int half){return side(0,-half);};
            if(p.span){
                int top=p.y-256;
                if(bounds.visible(x,0,z,c,s,256,0)){
                    int first=-1,last=0;
                    for(int t=0;t<p.span;t+=512){
                        int height=p.span-t;if(height>512)height=512;
                        if(outside(2*(y-256-t)-height,2*(bounds.height+height)))continue;
                        if(first<0)first=t;
                        last=t+height;
                    }
                    if(first>=0)emit(p.second,p.x,top-first,p.z,top-last,across(128),away(128),0,31,true);
                }
                if(bounds.visible(x,y-256,z,c,s,768,256)){
                    emit(p.main,p.x,top+128,p.z,top-128,384,0,0,31,false);
                    emit(p.main,p.x,top+128,p.z,top-128,0,384,0,31,false);
                }
            }else{
                int cx=p.x+side(0,128),cz=p.z+side(128,0);
                if(bounds.visible(x,y,z,c,s,512,512))
                    emit(p.main,cx,p.y+256,cz,p.y-256,across(256),away(256),p.turn,31,false);
                if(p.opacity&&bounds.visible(x,y,z,c,s,1536,1536))
                    emit(p.second,cx,p.y+768,cz,p.y-768,across(768),away(768),0,p.opacity,false);
            }
        }
    }
};
}
