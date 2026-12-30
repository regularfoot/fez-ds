#pragma once
#include "backdrop.hpp"
#include "scanline.hpp"
namespace campaign {
struct Weather {
    SkyAsset data;
    Pixel fog=0;
    CloudSpan spans[CloudRuns];
    NightPoint stars[1024];
    unsigned level=~0u;
    bool nightLoaded=false;
    Backdrop horizon;
    unsigned horizonAt=0;
    static int mix(int a,int b,int t){return a+(((b-a)*t+128)>>8);}
    static int nearest(float f){return int(f+(f<0?-.5f:.5f));}
    static Pixel bleach(Pixel c,int a){
        int r=c&31,g=(c>>5)&31,b=(c>>10)&31;
        return 0x8000|mix(r,31,a)|(mix(g,31,a)<<5)|(mix(b,31,a)<<10);
    }
    void load(const Game& g){
        if(level==g.location)return;
        level=g.location;
        auto& e=bank.entry();
        if(!e.weather){data={};return;}
        unsigned start=e.local+e.weather,n=0;
        if(!fetch(start,&data,sizeof data))fault(16);
        for(auto& mask:data.mask)if(mask.end>n)n=mask.end;
        if(n>CloudRuns||(n&&!fetch(start+sizeof data,spans,n*sizeof(CloudSpan))))fault(16);
        horizonAt=start+sizeof(data)+n*sizeof(CloudSpan);
        if(data.stars&&!nightLoaded){
            auto& m=bank.catalog();
            if(m.starCount>1024||!fetch(m.stars,stars,m.starCount*sizeof(NightPoint)))fault(16);
            nightLoaded=true;
        }
    }
    bool canScroll(const Game& g){
        load(g);
        if(!(data.changing>>1))return false;
        horizon.load(g,horizonAt,data.changing>>1);
        horizon.size(g);
        return true;
    }
    void gradient(Pixel* ramp,const Game& g,int strip,int rows,bool scroll){
        // Normalized linear sampling is centred halfway between texels.
        // Match the flat village and keep midnight continuous.
        unsigned hour=(unsigned(g.sun.hour*256)+24*256-128)%(24*256);
        int h=hour>>8,next=(h+1)%24;
        int sample[8][3];
        for(int i=0;i<8;i++)for(int k=0;k<3;k++){
            int shift=16-k*8;
            sample[i][k]=mix((data.color[h][i]>>shift)&255,(data.color[next][i]>>shift)&255,hour&255);
        }
        for(int y=0;y<rows;y++){
            int screenY=!scroll?y:96+nearest((strip+y-127.5f)*horizon.vertical/256);
            int q=(2*screenY+1)*256/48-128;
            if(q<0)q=0;
            if(q>1792)q=1792;
            int k=q>>8,l=k<7?k+1:7;
            unsigned color=0x8000;
            for(int i=0;i<3;i++)color|=(mix(sample[k][i],sample[l][i],q&255)>>3)<<(i*5);
            if(!bank.entry().weather)color=0x8821;
            ramp[y]=color;
            if(y==96)fog=color;
        }
    }
    void paint(Pixel* dst,const Game& g,int first,int rows,bool scroll,Pixel* ramp){
        gradient(ramp,g,first,rows,scroll);
        for(int y=0;y<rows;y++){
            auto color=ramp[y];
            auto row=reinterpret_cast<unsigned*>(dst+y*256);
            unsigned pair=color|(color<<16);
            scanline::fill(row,pair,1);
        }
    }
    void strip(Pixel* dst,const Game& g,int first,bool scroll,uint32_t* cover){
        Pixel ramp[192];
        int rows=first==192?64:192;
        paint(dst,g,first,rows,scroll,ramp);
        if(!scroll)return;
        auto side=g.room().side;
        float co=side==0?1:side==2?-1:0,si=side==1?1:side==3?-1:0;
        horizon.draw(dst,g,co,si,data,first-128,rows,cover?cover+first*16:nullptr);
    }
    // Side-view camera. Glasses prepare a separate stationary panorama.
    void draw(Pixel* dst,const Game& g,float co,float si,int left,int top){
        load(g);
        Pixel ramp[192];
        paint(dst,g,0,192,false,ramp);
        auto& field=g.air.clouds;
        int night=(data.changing&1)?int(g.sun.night()*256):0;
        if(field.masks)for(const auto& p:field.items){
            if(!p.visibility)continue;
            const auto& mask=data.mask[p.mask];
            if(mask.begin==mask.end)continue;
            int scale=256;
            int u=nearest(16*(co*p.x-si*p.z))-left;
            int v=-nearest(16*p.y)-top;
            u-=mask.width*scale/512;v-=mask.height*scale/512;
            if(u>=256||v>=192||u+mask.width*scale/256<0||v+mask.height*scale/256<0)continue;
            int opacity=(p.layer==0?256:p.layer==1?154:77)*(256-(night*3>>2))>>8;
            opacity=nearest(opacity*p.visibility*p.visibility);
            for(unsigned k=mask.begin;k<mask.end;k++){
                auto a=spans[k];
                int x0=u+((a.x*scale)>>8),x1=u+(((a.end+1)*scale+255)>>8);
                if(x0<0)x0=0;
                if(x1>256)x1=256;
                if(x0>=x1)continue;
                int y0=v+(a.y*scale>>8),y1=v+(((a.y+1)*scale+255)>>8);
                for(int y=y0;y<y1;y++)if(unsigned(y)<192){
                    auto c=bleach(ramp[y],opacity*a.alpha/15);
                    for(int x=x0;x<x1;x++)dst[y*256+x]=c;
                }
            }
        }
        if(data.stars&&night){
            int shift=nearest(128*g.drawAngle())+left/8;
            for(unsigned i=0;i<bank.catalog().starCount;i++){
                auto a=stars[i];
                int x=((a.x-shift+512)&511)-128,y=((int(a.y)-top/8)&255)-32;
                if(unsigned(x)<256&&unsigned(y)<192)dst[y*256+x]=bleach(ramp[y],a.bright?night:night/2);
            }
        }
    }
};
}
