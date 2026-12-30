#pragma once
#include "world.hpp"

#ifdef FEZ_FULL
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
namespace campaign {
// The small waterfalls are upright FEZ planes. A separate painted
// reverse face can be longer than the front and has no spray of its own.
// Signed axes are the right vector of the authored texture, +/-X or +/-Z.
struct Stream {
    float x,z,top,bottom,width;
    unsigned frame;
    int axis;
    bool twoSided,splash,repeat;

    int rightX()const{return axis==1?1:axis==-1?-1:0;}
    int rightZ()const{return axis==2?1:axis==-2?-1:0;}
    bool facing(float eyeX,float eyeZ)const{
        return twoSided||rightX()*(eyeZ-z)>rightZ()*(eyeX-x);
    }
    template<class Emit>static void each(const Game& g,unsigned j,Emit emit){
        auto& r=g.room();auto& s=r.sprites[j];
        const auto& p=r.planes[s.id>>24];
        const auto a=p.actor();
        float top=s.pos.y+r.offsets[(s.id>>16)&255]+s.dz*.5f;
        float bottom=top-s.dz;
        const float water=r.water-.5f;
        const bool spray=(a==46||a==47)&&bottom<=water;
        if(spray)bottom=water;
        if(top<=bottom)return;
        // The exporter checks that these are unit, axis-aligned normals.
        const float y=p.rotation[1],w=p.rotation[3];
        int nx=roundf(2*y*w),nz=roundf(1-2*y*y);
        float age=(int(j)==g.speaker||g.act==Act::Delivery?g.clock:g.elapsed)+.31f*j;
        auto frame=[&](unsigned clip){return r.clips[clip].begin+r.atTime(clip,age);};
        if(spray){
            unsigned id=frame(s.walk);
            auto& f=r.frames[id];
            Stream foam{s.pos.x+nx/16.f,s.pos.z+nz/16.f,water+f.h/16.f,water,
                        f.w/16.f,id,1,true,true,false};
            emit(foam);
            foam.axis=2;
            emit(foam);
        }
        emit(Stream{s.pos.x,s.pos.z,top,bottom,s.dx,frame(s.idle),
                    nz?nz:-2*nx,p.doubleSided(),false,p.repeat()});
    }
    static bool tiled(const Room& r,const Sprite& s){
        if(s.type!=Decoration)return false;
        const auto& p=r.planes[s.id>>24];
        // Two matching sewer backs use a stretched 6x16 cel rather than
        // repeated strips. Their height is stored in the same world units.
        return (p.repeat()&&p.actor()!=79)||(!p.flags&&s.dz>s.speed+1.f/16);
    }
    // When the room's sprite bank is resident, read the frame in place.
    // Scope takes over that space and uses the same indices through NitroFS.
    const Pixel* data(const Room& r,Pixel* temp)const{
        auto& f=r.frames[frame];
        Graphic art{};
        if(!bank.asset(bank.entry().assets+frame*sizeof art,&art,sizeof art)||
           !art.w||art.w!=f.w||art.h!=f.h||art.w>32||art.h>32)fault(10);
        unsigned size=art.w*art.h*sizeof(Pixel);
        if(art.offset>=bank.entry().size&&art.offset+size<=bank.assetEnd)
            return reinterpret_cast<const Pixel*>(bank.area+art.offset);
        if(!bank.asset(art.offset,temp,size))fault(10);
        return temp;
    }
};
}
#ifdef FEZ_FULL
#pragma GCC pop_options
#endif
