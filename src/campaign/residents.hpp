#pragma once
#include "streams.hpp"
#include "scope_order.hpp"
#include "gate_view.hpp"
#include "rift_page.hpp"
#include "body_effects.hpp"

#ifdef FEZ_FULL
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
namespace campaign {
// Freeze the cel on entry, keeping its authored plane or its camera-facing
// axis. All instances sharing a cel use one copy in bank D. This leaves
// room for the wall mesh and the large 128x128 signs in INDUSTRIAL_CITY.
struct Residents {
    static constexpr unsigned Max=72;
    struct Texture {
        Pixel palette[16];
        uint16_t frame,slot,offset;
        uint8_t u,v,wx,hy,depth;
        unsigned words()const{return (2*depth)<<(wx+hy);}
        unsigned address()const{return slot*(depth==2?4:2);}
    };
    struct Quad {
        int16_t x,z,top,bottom,half;
        int8_t dx,dz;
        uint8_t image,alpha;
        bool flip,two;
        bool billboard()const{return !dx&&!dz;}
        bool corners(int c,int s,int& x0,int& z0)const{
            if(billboard()){
                x0=(half*c+2048)>>12;
                z0=(-half*s+2048)>>12;
            }else{
                int facing=dx*c-dz*s;
                if((!two&&facing<=0)||(facing>=-4&&facing<=4))return false;
                x0=half*dx;
                z0=half*dz;
            }
            return true;
        }
    };
    Texture texture[Max];
    Quad quad[Max];
    unsigned count,active,words;
    WatcherEyes eyes;
    FrozenEffects frozen;
    unsigned wires,firstRift;
    // Bit 4 is the body. Bits 0..3 follow its edges clockwise from
    // top left. Only the rifts at the end of the list have strokes.
    uint8_t visible[Max];
    unsigned quads()const{return count+2*eyes.count+frozen.planes+wires;}
    bool blended;
    // The flare sheet has black opaque corners and hundreds of colours.
    // Approximate addition on the 3D engine with a five-bit intensity,
    // deriving the eight palette entries from the room's own flare.
    static void glow(Texture& t,const Graphic& frame,Pixel* pixels,uint32_t* data){
        if(frame.w!=64||frame.h!=64||!bank.asset(frame.offset,pixels,8192))fault(13);
        t.depth=8;t.u=t.v=64;t.wx=t.hy=3;
        unsigned total[8][4]{};
        auto dst=reinterpret_cast<uint8_t*>(data);
        for(unsigned j=0;j<4096;++j){
            Pixel c=pixels[j];
            unsigned r=c&31,g=(((c>>5)&31)+1)>>1,b=(((c>>10)&31)+2)>>2;
            auto intensity=r>g?r:g;if(b>intensity)intensity=b;
            unsigned n=intensity>>2;
            dst[j]=uint8_t((intensity<<3)|n);
            auto& sum=total[n];
            sum[0]+=r;sum[1]+=g;sum[2]+=b;sum[3]+=intensity;
        }
        for(unsigned j=0;j<8;++j){
            unsigned norm=total[j][3];
            unsigned rgb=0;
            if(norm)for(int k=0;k<3;++k)rgb|=((total[j][k]*31+norm/2)/norm)<<(5*k);
            t.palette[j]=0x8000|rgb;
        }
    }
    static unsigned power(unsigned n){
        unsigned i=0;
        while((8u<<i)<n)++i;
        return i;
    }
    // A 128x128 image occupies at most the first 32 KiB of the old
    // side bitmap. The packed words share the still empty sky bitmap.
    static unsigned convert(Texture& out,const Graphic& frame,Pixel* pixels){
        if(!frame.w||!frame.h||frame.w>128||frame.h>128)fault(13);
        unsigned size=frame.w*frame.h;
        if(!bank.asset(frame.offset,pixels,size*2))fault(10);
        out.u=frame.w;out.v=frame.h;
        out.wx=power(out.u);out.hy=power(out.v);
        unsigned colors=1;
        out.palette[0]=0;
        for(unsigned i=0;i<size;++i){
            auto c=pixels[i];
            if(!c)continue;
            unsigned n=1;
            while(n<colors&&out.palette[n]!=c)++n;
            if(n==colors){
                if(n>=16)fault(13);
                out.palette[colors++]=c;
            }
            pixels[i]=n;
        }
        out.depth=colors<=4?2:4;
        while(colors<16)out.palette[colors++]=0;
        return (out.words()+31)>>5;
    }
    static void pack(const Texture& tex,const Pixel* pixels,uint32_t* dst){
        unsigned w=8u<<tex.wx,h=8u<<tex.hy;
        unsigned step=32/tex.depth;
        if(w==8&&step==16){
            // Two rows occupy one word in a narrow 4-colour texture.
            for(unsigned y=0;y<h;y+=2){
                unsigned word=0;
                for(unsigned j=0;j<2&&y+j<tex.v;++j)
                    for(unsigned x=0;x<tex.u;++x)
                        word|=unsigned(pixels[(y+j)*tex.u+x])<<(j*16+2*x);
                *dst++=word;
            }
            return;
        }
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;x+=step){
            unsigned bits=0;
            if(y<tex.v)for(unsigned i=0;i<step&&x+i<tex.u;++i)
                bits|=unsigned(pixels[y*tex.u+x+i])<<(i*tex.depth);
            *dst++=bits;
        }
    }
    // A frozen inspection and the live side view need the same sprite.
    // In particular, takeoff/landing start at age zero, not level time.
    static unsigned npcFrame(const Game& g,unsigned j,unsigned clip){
        auto& r=g.room();auto& s=r.sprites[j];
        float time=(int(j)==g.speaker||g.act==Act::Delivery?g.clock:g.elapsed)+.31f*j;
        if(s.owl())time=g.owlState(s).age;
        bool mail=g.delivering(s);
        if(mail)time=g.mailAge-(g.mailAge>=g.insertAt?g.insertAt:g.mailAge>=3?3:0);
        unsigned cel=s.patrol()&&!mail?g.patrols[s.patrol()-1].cel(r,clip):r.atTime(clip,time);
        return r.clips[clip].begin+cel;
    }
    void load(const Game& g,const int* eye,Pixel* pixels,uint32_t* data,
              unsigned& limit,unsigned reserved){
        firstRift=Max;memset(visible,16,sizeof visible);
        count=active=words=wires=0;eyes.count=frozen.count=frozen.planes=0;blended=false;
        auto& r=g.room();
        auto image=[&](unsigned frame,bool flare){
            unsigned id=0;
            while(id<active&&texture[id].frame!=frame)++id;
            if(id==active){
                ScopeOrder::service();
                Graphic f{};
                if(frame>=r.info.frames||!bank.asset(bank.entry().assets+frame*sizeof f,&f,sizeof f))fault(10);
                if(id>=Max)fault(13);
                auto& tex=texture[id];
                unsigned slots;
                if(flare){
                    if(words+1024>256*192/2)fault(13);
                    glow(tex,f,pixels,data+words);slots=32;blended=true;
                }else slots=convert(tex,f,pixels);
                if(limit<reserved+slots||words+tex.words()>256*192/2)fault(13);
                limit-=slots;
                tex.slot=limit;tex.frame=frame;tex.offset=words;
                if(!flare)pack(tex,pixels,data+words);
                words+=tex.words();++active;
                ScopeOrder::service();
            }
            return id;
        };
        auto put=[&](unsigned frame,Vec3 center,float width,float height,
                     int dx,int dz,bool two,bool flip,float opacity){
            int x=px256(center.x)-eye[0]*16,z=px256(center.z)-eye[2]*16;
            int half=px256(width*.5f);
            int top=px256(center.y+height*.5f)-eye[1]*16;
            int bottom=px256(center.y-height*.5f)-eye[1]*16;
            if(half<1||top<=bottom||x-half< -32768||x+half>32767||
                z-half< -32768||z+half>32767||top>32767||bottom< -32768)return;
            int alpha=int(bounded(opacity)*31+.5f);if(!alpha)return;
            unsigned id=image(frame,false);
            if(count>=Max)fault(13);
            if(alpha<31)blended=true;
            quad[count++]={int16_t(x),int16_t(z),int16_t(top),int16_t(bottom),int16_t(half),
                           int8_t(dx),int8_t(dz),uint8_t(id),uint8_t(alpha),flip,two};
        };
        for(unsigned j=0;j<r.info.sprites;++j){
            auto& s=r.sprites[j];
            if(s.type!=Decoration&&s.type!=Npc)continue;
            if(s.type==Decoration){
                float time=(int(j)==g.speaker||g.act==Act::Delivery?g.clock:g.elapsed)+.31f*j;
                auto& p=r.planes[s.id>>24];
                if(p.actor()==79||Stream::tiled(r,s)||g.heart.phase==Game::Heart::Absent||
                   (p.neon()&&g.air.signs[s.id>>24].off))continue;
                auto center=s.pos;center.y+=r.offsets[(s.id>>16)&255];
                float opacity=1;
                if(p.inscription()){
                    opacity=g.inscription<0?g.sun.night():1-bounded(g.inscription*.25f);
                    // The original bias of .001 is below one VTX_16 unit.
                    center.x-=1.f/256;
                }
                if(p.sync())time=g.elapsed;
                unsigned id=r.clips[s.idle].begin+r.atTime(s.idle,time);
                int dx=0,dz=0;
                if(!p.billboard()){
                    float y=p.rotation[1],w=p.rotation[3];
                    dx=roundf(1-2*y*y);dz=-roundf(2*y*w);
                }
                put(id,center,s.dx,s.dz,dx,dz,p.doubleSided()||p.cross(),false,opacity);
                if(p.cross())put(id,center,s.dx,s.dz,-dz,dx,true,false,opacity);
            }else{
                float opacity=g.npcOpacity(j);
                if(opacity<=0)continue;
                auto pose=g.pose(j);
                if(pose.clip>=r.info.clips||!r.clips[pose.clip].count)continue;
                unsigned id=npcFrame(g,j,pose.clip);
                auto& f=r.frames[id];
                pose.pos.y+=f.h/32.f;
                put(id,pose.pos,f.w/16.f,f.h/16.f,0,0,true,pose.left,opacity);
            }
        }
        if(g.location==Village&&!g.mailRead){
            auto& f=r.frame(LetterTube,0);
            put(r.clips[LetterTube].begin,g.capsule(),f.w/16.f,f.h/16.f,0,0,true,false,1);
        }
        if(r.hubGate()){
            auto* sheet=GateSheet::at(bank.area,bank.entry().size);
            if(!sheet)return;
            auto p=r.gatePanel();
            for(unsigned face=0;face<4;face++){
                auto dest=g.warpDestination(face);
                if(dest==LocationCount)continue;
                auto n=Room::unproject(face,0,0,1);
                int x=px256(p.x)-16*eye[0]+400*int(n.x);
                int z=px256(p.z)-16*eye[2]+400*int(n.z);
                int y=px256(p.y)-16*eye[1];
                if(x< -32272||x>32271||z< -32272||z>32271||y< -32272||y>32271)continue;
                if(count>=Max||active>=Max)fault(13);
                auto& t=texture[active];
                t.depth=16;t.wx=t.hy=3;t.u=t.v=62;
                unsigned slots=t.words()/32;
                if(limit<reserved+slots||words+t.words()>256*192/2)fault(13);
                limit-=slots;t.slot=limit;t.offset=words;t.frame=uint16_t(0xfff0+face);
                auto panel=reinterpret_cast<Pixel*>(data+words);
                GateView pane{*sheet,panel,1,0,-30.5f/16,62};
                pane.render(g,face,dest,n.z,n.x,g.sightPoint());
                words+=t.words();
                quad[count++]={int16_t(x),int16_t(z),int16_t(y+496),int16_t(y-496),496,
                               int8_t(n.z),int8_t(-n.x),uint8_t(active++),31,false,false};
                ScopeOrder::service();
            }
        }
        firstRift=count;
        if(g.holes.enabled)rifts(g,eye,data,limit,reserved);
        for(unsigned j=firstRift;j<count;++j){
            unsigned mask=rim(quad[j]);
            visible[j]=16|mask;
            wires+=2+!!(mask&8)+!!(mask&2);
        }
        eyes.load(g,eye);
        frozen.load(g,eye,image);
    }
    void rifts(const Game& g,const int* eye,uint32_t* data,unsigned& limit,unsigned reserved){
        auto art=RiftPage::get(bank.permanent,bank.catalog().fixedBytes);
        if(!art)return;
        for(unsigned j=0;j<g.story.holeCount(g.location);++j){
            auto& box=g.story.holes[g.story.firstHole[g.location]+j];
            auto mid=box.center();
            float dx=box.high.x-box.low.x,dz=box.high.z-box.low.z;
            int y=px256(mid.y)-eye[1]*16;
            int h=px256(box.high.y-box.low.y)>>4;
            for(unsigned side=0;side<4;++side){
                auto n=Room::unproject(side,0,0,1);
                int x=px256(mid.x+.5f*n.x*dx)-eye[0]*16;
                int z=px256(mid.z+.5f*n.z*dz)-eye[2]*16;
                if(x*int(n.x)+z*int(n.z)>=0)continue;
                int w=px256(side&1?dz:dx)>>4,half=w*8;
                if(x-half< -32768||x+half>32767||z-half< -32768||z+half>32767||
                   y-h*8< -32768||y+h*8>32767)continue;
                if(count>=Max||active>=Max)fault(13);
                auto& t=texture[active];
                t.u=w;t.v=h;t.wx=power(w);t.hy=power(h);t.depth=2;
                unsigned slots=(t.words()+31)/32;
                if(limit<reserved+slots||words+t.words()>256*192/2)fault(13);
                limit-=slots;t.slot=limit;t.offset=words;t.frame=RiftPage::Frame+4*j+side;
                memset(t.palette,0,sizeof t.palette);
                memcpy(t.palette,art->palette,sizeof art->palette);
                unsigned stride=2<<t.wx;
                auto p=reinterpret_cast<uint8_t*>(data+words);
                memset(p,0,t.words()*4);
                for(int k=0;k<h;k++){
                    auto row=p+k*stride;
                    memset(row,0x55,w/4);
                    if(w&2)row[w/4]=5;
                }
                for(unsigned a=0;a<art->stars;a++){
                    unsigned star=art->points[a];
                    for(int k=(star>>6)&63;k<h;k+=64)
                        for(int i=star&63;i<w;i+=64){
                            auto& q=p[k*stride+(i>>2)];
                            int shift=(i&3)*2;
                            q=(q&~(3<<shift))|((star>>12)<<shift);
                        }
                }
                words+=t.words();
                quad[count++]={int16_t(x),int16_t(z),int16_t(y+h*8),int16_t(y-h*8),int16_t(half),
                               int8_t(n.z),int8_t(-n.x),uint8_t(active++),31,false,true};
                ScopeOrder::service();
            }
        }
    }
    static int px256(float x){return int(x*256+(x<0?-.5f:.5f));}
    // Reproduce the projection of the textured VTX_16 quad. Keep all
    // four homogeneous components, including for points behind the eye.
    struct Corner {int v[4];};
    static void project(const int* matrix,const Quad& q,int dx,int dz,Corner* edge){
        for(int i=0;i<4;i++){
            int side=i==1||i==2?1:-1;
            int x=q.x+side*dx,z=q.z+side*dz,y=i<2?q.top:q.bottom;
            for(int k=0;k<4;k++)
                edge[i].v[k]=matrix[12+k]+((x*matrix[k]+y*matrix[k+4]+z*matrix[k+8])>>12);
        }
    }
    // Expand X and Y by more than a stroke, even at the near plane.
    // Reject a face or a stroke only if one plane excludes every vertex.
    static unsigned outside(const Corner& p){
        int w=p.v[3],far=w+4+((__builtin_abs(w)+31)>>5);
        return (p.v[0]<-far)|((p.v[0]>far)<<1)|((p.v[1]<-far)<<2)|((p.v[1]>far)<<3)|
               ((p.v[2]<-w-4)<<4)|((p.v[2]>w+4)<<5);
    }
    // Rift faces are already selected from the eye position. A plane
    // running parallel to the gaze can still fill one side of the view.
    bool corners(unsigned id,int c,int s,int& x,int& z)const{
        auto& q=quad[id];
        if(id<firstRift)return q.corners(c,s,x,z);
        x=q.dx*q.half;z=q.dz*q.half;
        return true;
    }
    // When two sides of a volume face the eye, their common vertical
    // edge lies inside the black silhouette. Keep only the outer edges.
    static unsigned rim(const Quad& q){
        int side=q.x*q.dx+q.z*q.dz;
        return 5|(side<=q.half?8:0)|(side>=-q.half?2:0);
    }
#ifdef FEZ_FULL
    __attribute__((noinline,optimize("Os")))
#endif
    unsigned clip(const int* matrix,int c,int s){
        unsigned saved=0;
        for(unsigned j=0;j<count;++j){
            auto& q=quad[j];
            unsigned mask=j<firstRift?0:rim(q);
            int dx,dz;
            unsigned out[4]={1,1,1,1};
            if(corners(j,c,s,dx,dz)){
                Corner points[4];
                project(matrix,q,dx,dz,points);
                for(int i=0;i<4;++i)out[i]=outside(points[i]);
            }
            unsigned keep=out[0]&out[1]&out[2]&out[3]?0:16;
            if(!keep)++saved;
            if(mask)for(int i=0;i<4;i++){
                if(!(mask&(1u<<i)))continue;
                if(out[i]&out[(i+1)&3])++saved;else keep|=1u<<i;
            }
            visible[j]=keep;
        }
        return saved;
    }
    // In clip space one LCD pixel is W/128 horizontally or W/96
    // vertically. Offset the minor axis of the projected line, keeping
    // Z and W at both ends. Foreground scenery still wins the depth test.
    // The four VTX_10 inputs (origin, X, Y, Z) select A, B, B', A' in
    // the matrix below, without a second perspective divide on the CPU.
    template<class Emit> void outline(const int* matrix,Emit emit)const{
        for(unsigned j=firstRift;j<count;++j){
            if(!(visible[j]&15))continue;
            auto& q=quad[j];
            Corner edge[4];project(matrix,q,q.half*q.dx,q.half*q.dz,edge);
            for(int i=0;i<4;i++){
                if(!(visible[j]&(1u<<i)))continue;
                Pixel ink=i==0||i==3?RiftPage::Blue:RiftPage::Red;
                auto a=edge[i].v,b=edge[(i+1)&3].v;
                if(a[3]<1&&b[3]<1)continue;
                auto delta=[&](int k){
                    return (int64_t(b[k])*a[3]-int64_t(a[k])*b[3])>>4;
                };
                // The common perspective divisor cancels in the slope.
                int x=4*delta(0),y=3*delta(1);
                int axis=__builtin_abs(x)>=__builtin_abs(y);
                int sign=(axis?x:-y)<0?-1:1;
                int m[16];
                for(int k=0;k<4;k++){
                    m[k]=m[k+4]=b[k]-a[k];m[k+8]=0;m[k+12]=a[k];
                }
                int scale=axis?96:128;
                int small=__builtin_abs(axis?y:x),large=__builtin_abs(axis?x:y);
                // A slightly higher rounding threshold on diagonals
                // keeps short strokes connected after integer clipping.
                int bias=small>large/5?scale*3/4:scale/2;
                if(a[3]>scale&&b[3]>scale&&unsigned(small)<(unsigned(a[3])*b[3]>>10)){
                    // Less than half a pixel of drift over the entire
                    // line. Snap both ends to the same pixel centre so
                    // clipping at an LCD edge cannot double the width.
                    int width=a[3]+b[3];
                    int p=scale*(a[axis]+b[axis]);
                    int center=2*((p+(p<0?1-width:0))/width)+1;
                    int aa=center*a[3]/(2*scale),bb=center*b[3]/(2*scale);
                    m[12+axis]=aa;
                    m[axis]=m[4+axis]=bb-aa;
                }
                m[4+axis]+=sign*((b[3]+bias)/scale);
                m[8+axis]=sign*((a[3]+bias)/scale);
                emit(ink,m);
            }
        }
    }
#ifdef FEZ_FULL
    __attribute__((noinline,optimize("Os"))) void borders(const int* matrix)const{
        if(!wires)return;
        IO32(0x040004a8)=0;
        IO32(0x040004a4)=(31u<<16)|0xc0|(1<<12);
        outline(matrix,[](Pixel color,const int* m){
            for(int k=0;k<16;++k)IO32(0x04000458)=m[k];
            IO32(0x04000480)=color&32767;
            IO32(0x04000500)=1;
            IO32(0x04000490)=0;
            IO32(0x04000490)=64;
            IO32(0x04000490)=64<<10;
            IO32(0x04000490)=64<<20;
            IO32(0x04000504)=0;
        });
        IO32(0x04000480)=0x7fff;
    }
    void upload(const uint32_t* data)const{
        if(!active)return;
        IO8(0x04000243)=0x80;IO8(0x04000244)=0x80;
        for(unsigned j=0;j<active;++j){
            auto& t=texture[j];
            unsigned dst=0x06860000+(t.slot-1024)*128;
            for(unsigned k=0;k<t.words();++k)IO32(dst+k*4)=data[t.offset+k];
            if(t.depth!=16)for(unsigned k=0;k<(t.depth==8?8:1u<<t.depth);++k)IO16(0x06880000+t.slot*32+k*2)=t.palette[k];
        }
        IO8(0x04000243)=0x8b;IO8(0x04000244)=0x83;
    }
    void render(int c,int s)const{
        for(unsigned j=0;j<count;++j){
            int dx,dz;
            auto& q=quad[j];
            if(!(visible[j]&16)||!corners(j,c,s,dx,dz))continue;
            auto& t=texture[q.image];
            IO32(0x040004a4)=((2+(j%62))<<24)|(q.alpha<<16)|0xc0|(1<<12);
            IO32(0x040004a8)=(t.slot<<4)|(t.wx<<20)|(t.hy<<23)|
                              ((t.depth==16?7:t.depth==2?2:3)<<26)|(1<<29);
            if(t.depth!=16)IO32(0x040004ac)=t.address();
            IO32(0x04000500)=1;
            for(int i=0;i<4;i++){
                bool right=i==1||i==2;
                int u=right!=q.flip?t.u*16-1:1;
                int v=i<2?1:t.v*16-1;
                IO32(0x04000488)=unsigned(u)|(unsigned(v)<<16);
                IO32(0x0400048c)=uint16_t(q.x+(right?dx:-dx))|(unsigned(i<2?q.top:q.bottom)<<16);
                IO32(0x0400048c)=uint16_t(q.z+(right?dz:-dz));
            }
            IO32(0x04000504)=0;
        }
        if(frozen.count){
            unsigned group=0;
            frozen.draw(c,s,[&](unsigned image,int x,int top,int z,int bottom,int dx,int dz,
                                unsigned rotation,unsigned alpha,bool repeat){
                auto& t=texture[image];
                IO32(0x040004a4)=((2+(group++%62))<<24)|(alpha<<16)|0xc0|(1<<12);
                IO32(0x040004a8)=(t.slot<<4)|(t.wx<<20)|(t.hy<<23)|(unsigned(repeat)<<17)|
                                  ((t.depth==8?6:t.depth==2?2:3)<<26)|(1<<29);
                IO32(0x040004ac)=t.address();
                IO32(0x04000500)=1;
                for(int i=0;i<4;i++){
                    bool right=i==1||i==2;
                    int u=right?t.u*16-1:1;
                    int v=i<2?1:(repeat?top-bottom:t.v*16)-1;
                    if(rotation)BodyEffects::turn(rotation,t.u*16,u,v);
                    IO32(0x04000488)=unsigned(u)|(unsigned(v)<<16);
                    IO32(0x0400048c)=uint16_t(x+(right?dx:-dx))|(unsigned(i<2?top:bottom)<<16);
                    IO32(0x0400048c)=uint16_t(z+(right?dz:-dz));
                }
                IO32(0x04000504)=0;
            });
        }
        if(!eyes.count)return;
        IO32(0x040004a8)=0;IO32(0x04000480)=WatcherEyes::Color&32767;
        IO32(0x040004a4)=(31u<<16)|0xc0|(1<<12);
        IO32(0x04000500)=1;
        eyes.draw(c,s,[&](int x,int y,int z){
            IO32(0x0400048c)=uint16_t(x)|(unsigned(y)<<16);
            IO32(0x0400048c)=uint16_t(z);
        });
        IO32(0x04000504)=0;IO32(0x04000480)=0x7fff;
    }
#endif
};
}
#ifdef FEZ_FULL
#pragma GCC pop_options
#endif

