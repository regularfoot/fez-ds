#pragma once
#include "camera.hpp"

namespace village {
// Two indexed pages in bank B. Thirty-one vertical samples share five
// cloud coverages and the two additive strengths of the original stars.
struct SkyPage {
    static constexpr int Rows=31;
    Pixel palette[256];
    int page;
    unsigned stamp;
    static int light(unsigned t){
        unsigned u=(t+4*Hour)%Day;
        if(u>=8*Hour)return 0;
        if(u>4*Hour)u=8*Hour-u;
        int n=(u*12+Hour)/int(2*Hour);
        return n>16?16:n;
    }
    static int mix(int a,int b,int t){return a+(((b-a)*t+128)>>8);}
    static int band(int y){return 1+y*Rows/192;}
    void colors(const Weather& w,unsigned t){
        int phase=(t+Day-Hour/2)%Day,h=phase/Hour,f=(phase%Hour)*256/Hour;
        int night=light(t);
        for(int i=1;i<=Rows;i++) {
            int v=(i*2-1)*1024/Rows-128;
            if(v<0)v=0;
            if(v>1792)v=1792;
            int k=v>>8,l=k<7?k+1:7;
            for(int j=0;j<8;j++){
                unsigned c=0;
                for(int s=0;s<3;s++){
                    auto texel=[&](int row){
                        auto sample=[&](int a){return (w.color[a][row]>>(16-8*s))&255;};
                        return mix(sample(h),sample((h+1)%24),f);
                    };
                    int a=mix(texel(k),texel(l),v&255);
                    if(j<6)a=mix(a,255,j*(45-night*2));
                    else a=mix(a,255,((w.starColor[j-6]>>(16-8*s))&255)*night/16);
                    c|=(a>>3)<<(5*s);
                }
                palette[i+Rows*j]=0x8000|c;
            }
        }
    }
    static void line(volatile Pixel* pixels,int start,int end,int n){
        if(start>=end)return;
        if(start&1){
            auto& d=pixels[start>>1];d=(d&255)|(n<<8);++start;
        }
        while(start+1<end){pixels[start>>1]=n*257;start+=2;}
        if(start<end){auto& d=pixels[start>>1];d=(d&0xff00)|n;}
    }
    static void star(volatile Pixel* pixels,int x,int y,int bright){
        if(unsigned(x)>=256||unsigned(y)>=192)return;
        line(pixels+128*y,x,x+1,band(y)+Rows*(6+bright));
    }
    static void stars(volatile Pixel* pixels,const Travel& game,const Lens* lens){
        auto& p=game.pack;auto& w=p.weather;
        auto list=p.get<Star>(w.stars);
        auto anchor=game.dotScene()||game.scene==Travel::Delivery?game.cameraPos:game.followPos;
        int sx=(game.basis().x(anchor)-W/2)/8,sy=int(anchor.y*2);
        int shift=(game.screenPose()*128+Steps)/(Steps*2)+sx;
        for(unsigned i=0;i<w.count;i++){
            auto a=list[i];
            if(!lens){
                star(pixels,((a.x-shift+512)&511)-128,((a.y+sy)&255)-32,a.bright);
                continue;
            }
            // Invert the source panoramic sampler. Its 512px texture
            // repeats twice in longitude and every 90 degrees in latitude.
            int lat=((a.y+sy)&255)-128;
            int lon=(int(a.x)-256-shift-int(game.room().side)*256+2048)&511;
            for(int j=0;j<2;j++){
                auto az=p.spin[((lon+2)/4+128*j)&255];
                for(int k=0;k<2;k++){
                    int angle=k?(lat<0?lat+256:lat-256):lat;
                    auto el=p.spin[((angle+2)>>2)&255];
                    int x,y,d;
                    lens->project(az.sine*el.cosine>>12,-el.sine,-az.cosine*el.cosine>>12,x,y,d);
                    if(d>2250)star(pixels,128+x*132/d,96-y*132/d,a.bright);
                }
            }
        }
    }
    static void clouds(volatile Pixel* pixels,const Travel& game,const Lens* lens){
        auto& p=game.pack;auto& w=p.weather;
        auto axis=game.basis();
        int cx=int(p.info.width*8),cz=int(p.info.depth*8);
        Vec3 anchor=game.dotScene()||game.scene==Travel::Delivery?game.cameraPos:game.followPos;
        int mx=int(anchor.x*16),mz=int(anchor.z*16),my=int(anchor.y*16);
        int zoom=65536/game.viewStep();
        for(auto& cloud:w.clouds){
            int k=cloud.layer;
            // Wind rate and parallax fall off across the three cloud bands.
            int phase=cloud.phi-int((game.clock*(32-12*k))>>4);
            auto az=p.spin[(phase>>8)&255],next=p.spin[((phase>>8)+1)&255];
            // Retain the fractional angle. A single whole table entry
            // moved the nearest clouds by more than ten trixels.
            az.sine=mix(az.sine,next.sine,phase&255);
            az.cosine=mix(az.cosine,next.cosine,phase&255);
            int x=((cx+205)*az.sine>>12),z=((cz+205)*az.cosine>>12);
            int y=(cloud.height-my*(4-k)/5+614*16+307)%614-307;
            auto& mask=w.mask[cloud.mask];
            int u,v,scale=zoom;
            if(lens){
                int d;
                lens->project(cx+x-lens->pos[0],y,cz+z-lens->pos[2],u,v,d);
                if(d<48)continue;
                scale=132*256/d;
                u=u*132/d;v=v*132/d;
            }else{
                if(axis.d(x,z)>0)continue;
                u=axis.u(cx+x-mx,cz+z-mz)*zoom>>8;
                v=(y*zoom>>8)-32;
            }
            int width=(mask.width*scale+128)>>8;
            int left=128+u-width/2,top=96-v-width/2;
            if(left>=256||top>=192||left+width<0||top+width<0)continue;
            auto spans=p.get<Streak>(mask.source);
            for(unsigned j=0;j<mask.count;j++){
                auto a=spans[j];
                int x0=left+((a.left*scale)>>8),x1=left+(((a.right+1)*scale+255)>>8);
                if(x0<0)x0=0;
                if(x1>256)x1=256;
                int y0=top+((a.y*scale)>>8),y1=top+(((a.y+1)*scale+255)>>8);
                int level=(a.alpha*(k==0?10:k==1?6:3)+5)/10;
                for(int t=y0;t<y1;t++)if(unsigned(t)<192&&level)
                    line(pixels+t*128,x0,x1,band(t)+level*Rows);
            }
        }
    }
    static void paint(volatile Pixel* pixels,const Travel& game,const Lens* lens){
        for(int y=0;y<192;y++){
            auto dest=reinterpret_cast<volatile uint32_t*>(pixels+y*128);
            auto v=band(y)*0x01010101u;
            for(int x=0;x<64;x++)dest[x]=v;
        }
        clouds(pixels,game,lens);
        if(light(game.sun))stars(pixels,game,lens);
    }
};
}
