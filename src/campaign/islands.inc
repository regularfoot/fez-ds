// Included in Viewer. The normal view and the middle of the flight
// project the same sparse image from the original entrance volume.
    struct Landing {
        float last=0,saved=0;
        bool flying=false;
    } landing;
    void islands(const Game& g,Vec3 focus){
        auto* page=bank.islands;
        if(!page||!g.hasLandscapes||g.fade>=1)return;
        auto& f=g.faraway;
        bool flying=f.landscape();
        float t=flying?smooth(f.time/Faraway::Reveal):0;
        unsigned haze=unsigned(28-24*t+.5f);
        Pixel fog=sky.fog;
        unsigned tint=unsigned(g.sun.night()*t*13);
        auto shade=[&](Pixel c){
            c=blend(c,fog,haze);
            return tint?blend(c,fog,tint):c;
        };
        float tide=g.history.waterOffset();
        float ppu=f.active()?f.zoom()*(16.f/3):16;
        unsigned first=0;
        int sea=192;
        // One inverse transform per axis for the whole island. Neighbouring
        // strips always sample the same grid, including at a fractional zoom.
        // The tile decoder runs after this pass. Its storage is idle now.
        static_assert(sizeof tiles.raw>=(256+192)*sizeof(int));
        tiles.input[0]=0;
        auto* tx=reinterpret_cast<int*>(&tiles.raw);
        auto* ty=tx+256;
        for(unsigned j=0;j<page->count;j++){
            auto& view=page->face[j];auto begin=first;first=view.end;
            auto normal=Room::unproject(view.side,0,0,1);
            float facing=normal.x*si+normal.z*co;
            if(facing<=.001f||(flying&&view.side!=g.room().doors[g.portal].side))continue;
            Vec3 p=view.center(focus,g.room().zoom(),tide,30);
            float cx=128+((p.x-focus.x)*co-(p.z-focus.z)*si)*ppu;
            float cy=96+(focus.y-p.y)*ppu;
            if(view.ocean()||(flying&&view.waterLocked()))
                sea=projection::nearest(cy-(view.water+tide)*.25f*ppu);
            float sx=ppu*facing/32,sy=ppu/32;
            if(fabsf(cx-128)>128+view.halfWidth*ppu*facing||
               fabsf(cy-96)>96+view.halfHeight*ppu)continue;
            auto axis=[](int* out,int n,float center,float scale){
                int pos=projection::nearest((.5f-center)*16384/scale);
                int step=projection::nearest(16384/scale);
                for(int i=0;i<n;++i,pos+=step)out[i]=pos>>14;
            };
            // The unzoomed frontal view takes exactly every second
            // source texel. Keep the same 14-bit starting phase as the
            // general sampler, including fractional camera movement.
            if(!f.active()&&projection::nearest(16384/sx)==32768){
                int left=projection::nearest((.5f-cx)*16384/sx)>>14;
                int top=projection::nearest((.5f-cy)*16384/sy)>>14;
                unsigned rb=7*(fog&0x7c1fu),gr=7*(fog&0x03e0u);
                for(unsigned k=begin;k<first;k++){
                    const auto& s=page->strips()[k];
                    int dx=left-s.x,dy=top-s.y;
                    int x0=(1-dx)>>1,x1=(s.w+1-dx)>>1;
                    int y0=(1-dy)>>1,y1=(s.h+1-dy)>>1;
                    if(x0<0)x0=0;
                    if(y0<0)y0=0;
                    if(x1>256)x1=256;
                    if(y1>192)y1=192;
                    if(x0>=x1||y0>=y1)continue;
                    auto* tex=reinterpret_cast<const Pixel*>(reinterpret_cast<const uint8_t*>(page)+s.texels);
                    for(int y=y0;y<y1;++y){
                        auto* src=tex+(dy+2*y)*s.w+(dx+2*x0);
                        auto* dst=pixels+256*y+x0;
                        for(int x=0;x<x1-x0;++x){
                            unsigned c=src[2*x];
                            if(c)dst[x]=0x8000|((((c&0x7c1f)+rb)>>3)&0x7c1f)|
                                ((((c&0x03e0)+gr)>>3)&0x03e0);
                        }
                    }
                }
                continue;
            }
            axis(tx,256,cx,sx);axis(ty,192,cy,sy);
            for(unsigned k=begin;k<first;k++){
                const auto& s=page->strips()[k];
                if(tx[0]>=s.x+s.w||tx[255]<s.x||ty[0]>=s.y+s.h||ty[191]<s.y)continue;
                auto* src=reinterpret_cast<const Pixel*>(reinterpret_cast<const uint8_t*>(page)+s.texels);
                int x0=int(cx+sx*s.x)-1,x1=int(cx+sx*(s.x+s.w))+1;
                int y0=int(cy+sy*s.y)-1,y1=int(cy+sy*(s.y+s.h))+1;
                if(x0<0)x0=0;
                if(y0<0)y0=0;
                if(x1>256)x1=256;
                if(y1>192)y1=192;
                while(x0<x1&&tx[x0]<s.x)++x0;
                while(x1>x0&&tx[x1-1]>=s.x+s.w)--x1;
                for(int y=y0;y<y1;y++){
                    unsigned row=ty[y]-s.y;
                    if(row>=s.h)continue;
                    auto* line=src+row*s.w;
                    for(int x=x0;x<x1;x++){
                        Pixel c=line[tx[x]-s.x];
                        if(c)pixels[y*256+x]=shade(c);
                    }
                }
            }
        }
        if(sea<192){
            // liquid.inc stores Water in BGR order. This water belongs
            // to the distant island, independently of the local liquid.
            Pixel fill=shade(rgb8(0x3d75fe)),crest=shade(rgb8(0xafcdff));
            if(sea>=0)scanline::fill(pixels+256*sea,crest*0x10001u,1);
            int start=sea<0?0:sea+1;
            scanline::fill(pixels+256*start,fill*0x10001u,192-start);
        }
    }

    // The lower LCD keeps its prior image while the shared dashboard
    // buffer holds the outgoing shot. Rebuild the dashboard on arrival.
    void paint(const Game& g,Pixel* previous=nullptr){
        auto& f=g.faraway;
        if(!f.active()||!previous){
            landing={};
            drawWorld(g);
            return;
        }
        bool flying=f.landscape();
        if(landing.flying!=flying){
            landing.flying=flying;
            landing.saved=landing.last;
            if(landing.saved>0)memcpy(previous,pixels,sizeof pixels);
        }
        landing.last=f.zoom()*(f.time>=Faraway::Reveal?4:1);
        float age=f.time-(flying?0:Faraway::Reveal);
        unsigned weight=0;
        if(landing.saved>0&&age>=0&&age<Faraway::Blend)
            weight=unsigned(32*(1-smooth(age/Faraway::Blend))+.5f);
        drawWorld(g,weight==32);
        if(!weight)return;
        int step=projection::nearest(4096*fminf(1,landing.saved/landing.last));
        for(int y=0;y<192;++y){
            int v=96+(((2*y-191)*step)>>13);
            auto* src=previous+256*v;
            int column=128*8192-255*step;
            for(int x=0;x<256;++x,column+=2*step){
                auto& c=pixels[y*256+x];
                c=blend(c,src[column>>13],weight);
            }
        }
    }
