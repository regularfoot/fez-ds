    // The alpha test was baked into the local atlas. Keep its pixels in
    // place when the entire sheet is resident. A streamed cel alone owns
    // sprite and invalidates the shared item animation.
    const Pixel* art(const Graphic& f){
        unsigned n=f.w*f.h*sizeof(Pixel);
        if(f.offset>=bank.entry().size&&f.offset+n<=bank.assetEnd)
            return reinterpret_cast<const Pixel*>(bank.area+f.offset);
        gemFrame=~0u;
        if(!bank.asset(f.offset,sprite,n))fault(10);
        return sprite;
    }

    // Orthographic projection of an upright strip, with a second
    // perpendicular strip for authored crosses. Only billboard planes
    // follow the camera. The two axes below are signed dot products
    // against screen right and camera depth, respectively.
    void panelStrip(Vec3 center,float width,float height,float along,float slope,
                    const Graphic& f,const Pixel* src,int alpha){
        int w=scaleEdge(px(width*fabsf(along)),sceneScale);
        int h=scaleEdge(px(height),sceneScale);
        int u=sceneX(center)-w/2,v=sceneY(center)-h/2;
        if(w<=0||h<=0||u>=256||v>=192||u+w<=0||v+h<=0)return;
        int x0=u<0?-u:0,x1=u+w>256?256-u:w;
        int y0=v<0?-v:0,y1=v+h>192?192-v:h;
        int mid=z(center);
        // Frontal views can clip the texture once, before the inner loop.
        if(w==f.w&&h==f.h&&fabsf(slope)<.001f&&alpha<0){
            int dir=along<0?-1:1;
            int first=dir<0?w-1-x0:x0;
            for(int j=y0;j<y1;++j){
                auto row=src+j*w;
                int dst=(v+j)*256+u;
                for(int i=x0,k=first;i<x1;++i,k+=dir){
                    auto c=row[k];
                    if(c&&mid>=depth[dst+i]){pixels[dst+i]=c;depth[dst+i]=mid;}
                }
            }
            return;
        }
        // Depth changes along an oblique panel. Compute it once for
        // each column, at the same sample centre as its texture lookup.
        int tx[256],dz[256];
        int delta=projection::nearest(slope*width*16*256)*(along<0?-1:1);
        for(int i=x0;i<x1;++i){
            int col=(2*i+1)*f.w/(2*w);
            tx[i-x0]=along<0?f.w-1-col:col;
            dz[i-x0]=mid+((((2*i+1-w)*delta)/(2*w)+128)>>8);
        }
        for(int j=y0;j<y1;++j){
            auto row=src+((2*j+1)*f.h/(2*h))*f.w;
            int dst=(v+j)*256+u;
            for(int i=x0;i<x1;++i){
                auto c=row[tx[i-x0]];
                if(!c)continue;
                int k=dst+i;
                if(dz[i-x0]<depth[k])continue;
                // The inscription writes colour only, even when opaque.
                if(alpha>=0)pixels[k]=blend(pixels[k],c,alpha);
                else{pixels[k]=c;depth[k]=dz[i-x0];}
            }
        }
    }
    void panel(const Game& g,unsigned j,const Sprite& s,const AnimatedPlane& a){
        if(a.neon()&&g.air.signs[s.id>>24].off)return;
        auto& r=g.room();
        Vec3 center=s.pos;center.y+=r.offsets[(s.id>>16)&255];
        int u=sceneX(center),v=sceneY(center);
        int w=scaleEdge(px(s.dx),sceneScale),h=scaleEdge(px(s.dz),sceneScale);
        if(u+w/2+1<=0||u-w/2>=256||v+h/2+1<=0||v-h/2>=192)return;
        float along=1,slope=0;
        if(!a.billboard()){
            // Atlas generation checks that these normals are axis-aligned.
            float y=a.rotation[1],q=a.rotation[3];
            int nx=projection::nearest(2*y*q),nz=projection::nearest(1-2*y*y);
            along=nx*si+nz*co;
            slope=nz*si-nx*co;
        }
        bool front=fabsf(along)>.001f&&(a.doubleSided()||a.cross()||along>0);
        bool cross=a.cross()&&fabsf(slope)>.001f;
        if(!front&&!cross)return;
        int alpha=-1;
        if(a.inscription()){
            float t=g.inscription<0?g.sun.night():1-bounded(g.inscription*.25f);
            alpha=projection::nearest(t*32);
            if(!alpha)return;
            center.x-=.001f;
        }
        auto clip=s.idle;
        if(clip>=r.info.clips||!r.clips[clip].count)return;
        float time=a.sync()?g.elapsed:
            (int(j)==g.speaker||g.act==Act::Delivery?g.clock:g.elapsed)+.31f*j;
        unsigned id=r.clips[clip].begin+(r.clips[clip].count==1?0:r.atTime(clip,time));
        Graphic f{};
        if(id>=r.info.frames||!bank.asset(bank.entry().assets+id*sizeof f,&f,sizeof f)||
            !f.w||!f.h||f.w*f.h>16384)return;
        auto source=art(f);
        if(front)panelStrip(center,s.dx,s.dz,along,slope,f,source,alpha);
        if(cross)panelStrip(center,s.dx,s.dz,-slope,along,f,source,alpha);
    }
