#pragma once
#include "gate_sheet.hpp"
#include "reward.hpp"

#if defined(__arm__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
namespace campaign {
// Sample the four-sided diorama at 16 pixels per world unit. The same
// 62x62 aperture becomes a clamped 64x64 direct-colour texture when
// entering the glasses. The two unused texels keep adjacent masks apart.
struct GateView {
    const GateSheet& sheet;
    Pixel* out;
    float facing,skew,origin;
    int width;
    struct Axis {
        int start,step,length;
        Axis(float offset,float delta,float span,float period,int size,float shift){
            float scale=period*size/span;
            start=int(roundf(65536*(size*(period*.5f+fmodf(shift,1.f))+offset*scale)));
            step=int(roundf(65536*delta*scale));
            // Clipping is relative to the layer, independent of wrapping.
            length=size;
        }
        int operator()(int i)const{return ((start+step*i)>>16)&(length-1);}
    };
    void plane(unsigned image,float w,float h,float x,float y,float z,float repeat=1,
               float du=0,float dv=0,int wall=0)const{
        auto& layer=sheet.layer[image];
        float f=wall<0?skew:wall>0?-skew:facing;
        if(f<.0001f)return;
        // Project both the side walls of the box and the cloud strips
        // through the opening. The centre of LCD texel (0,0) is (.5,.5).
        float px=origin-x*facing-z*skew;
        int left=int(ceilf((-w*.5f*f-px)*16));
        int right=int(ceilf((w*.5f*f-px)*16));
        int top=int(ceilf((-h*.5f-y)*16+30.5f));
        int bottom=int(ceilf((h*.5f-y)*16+30.5f));
        if(left<0)left=0;
        if(right>width)right=width;
        if(top<0)top=0;
        if(bottom>62)bottom=62;
        if(right<=left||bottom<=top)return;
        Axis u((px+left/16.f)/f,1/(16*f),w,repeat,layer.w,du);
        Axis v(y-30.5f/16,1/16.f,h,repeat,layer.h,dv);
        uint16_t source[64];
        int n=right-left;
        for(int i=0;i<n;++i)source[i]=u(i);
        // Group columns by atlas tile. A zero cell skips all covered
        // scanlines without reading any palette or destination pixels.
        for(int i=0;i<n;){
            int end=i+1;
            while(end<n&&(source[end]>>4)==(source[i]>>4))++end;
            for(int j=top;j<bottom;){
                unsigned sy=v(j),stop=j+1;
                while(int(stop)<bottom&&(v(stop)>>4)==int(sy>>4))++stop;
                auto tile=sheet.get(layer.cell(source[i],sy));
                if(tile)for(int row=j;row<int(stop);row++){
                    auto dst=out+64*row+left;
                    unsigned t=v(row);
                    for(int k=i;k<end;k++){
                        unsigned color=tile->texel(source[k],t);
                        if(image==GateSheet::GraveRain)dst[k]=reward::add(dst[k],color,32);
                        else if(color>>16){
                            unsigned a=color>>16;
                            dst[k]=a==32?Pixel(color):Pixel(reward::blend(dst[k],color,a));
                        }
                    }
                }
                j=int(stop);
            }
            i=end;
        }
    }
    void draw(unsigned dest,float x,float y,float dx,float dy,float along,float time)const{
        using I=GateSheet;
        memset(out,0,64*64*sizeof(Pixel));
        auto drift=[&](float speed,float d=0.f){return fmodf(time*speed+d,16.f)-8.f;};
        auto box=[&](unsigned image,float size,float height,float repeat){
            float u=image==I::SewerBricks?along/8:0;
            float v=image==I::SewerBricks?dy/8:0;
            for(int i=-1;i<=1;i++)plane(image,size,height,-i*size*.5f,0,i?0:-size*.5f,repeat,u,v,i);
        };
        if(dest==IndustrialHub){
            box(I::IndustrySky,10,4,1);
            plane(I::IndustryB,8,8,x+drift(1),y+2,-8);
            plane(I::IndustryF,8,8,x+drift(1,8),y-2,-8);
        }else if(dest==AreaSewerHub){
            box(I::SewerBricks,16,16,4);
            plane(I::Sewage,128,8,x,y-4,8);
        }else if(dest==AreaGraveyardGate){
            plane(I::GraveSky,16,16,0,0,0,1,along/16,dy/16);
            for(unsigned i=0;i<3;i++)plane(I::GraveC+i,32,16,x+drift((1<<i)*.5f),y+2.5f,-8);
            plane(I::GraveRain,16,16,0,0,0,2,along/32,dy/32-time*5);
        }else{
            bool zu=dest==AreaZuCityRuins;
            if(zu)plane(I::ZuSky,16,32,0,0,0,1,-dx/16,dy/32);
            else box(I::NatureSky,10,4,1);
            for(unsigned i=0;i<3;i++)plane((zu?I::AboveC:I::WaterfrontC)+i,
                32,32,x+drift(.25f*(1<<i)),y+(zu?-1.5f:.5f),-8);
        }
    }
    void render(const Game& g,unsigned face,unsigned dest,float c,float s,Vec3 eye)const{
        auto p=g.room().gatePanel();
        auto& w=g.warp;
        float dx=(eye.x-p.x)*c-(eye.z-p.z)*s;
        float x=((w.focus.x-p.x)*c-(w.focus.z-p.z)*s)/2.5f;
        draw(dest,x,(w.focus.y-p.y)/2.5f,dx,eye.y-p.y,(c-s)*dx,w.panelTime[face]);
    }
};
}
#if defined(__arm__) && !defined(__clang__)
#pragma GCC pop_options
#endif
