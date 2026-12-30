#include "paint.hpp"
#include "catalog.hpp"
#include "collectible.hpp"
#include "starfield.hpp"
#include "stationery.hpp"
#include <lz4.h>
#include <lz4hc.h>
#include <map>
#include <thread>
#include <cstdlib>
#include <atomic>
#include <mutex>
#include <fstream>
#include <iostream>
using namespace campaign;
#include "gate_ds.hpp"
struct Buffer : vector<uint8_t>{
    unsigned pad(unsigned unit=4){resize((size()+unit-1)&~(unit-1));return size();}
    template<class T>unsigned put(const T* ptr,size_t count=1){
        unsigned n=pad();
        if(count)insert(end(),(const uint8_t*)ptr,(const uint8_t*)(ptr+count));
        return n;
    }
    template<class T,unsigned N>void put(const Table<T,N>& t,unsigned count){
        require(!count||t.data,"Missing room table");
        put(t.data,count);
    }
};
static string dir,lensFile;
static Index indexFile{};
static Buffer resident;
#include "rifts_ds.hpp"
// The first sync can reuse an authored contact only if the stored bytes
// are identical to the neutral pose used by Game::syncBodies. Check the
// four projections at export time. Fall back for a future nonmatching
// tileset. Watchers shrink upon entry, so the engine always updates them.
static bool projectedContacts(const Room& r){
    if(!r.shapeCount)return false;
    for(unsigned side=0;side<4;++side){
        for(unsigned k=r.movingRange[side];k<r.movingRange[side+1];++k){
            const auto& p=r.platforms[r.movable[k]];
            if(!p.shape())continue;
            const auto& s=r.shapes[p.shape()-1];
            const auto& b=r.bodies[s.body];
            if(b.actor==Watcher)continue;
            auto middle=[](float c,float axis){return (c-axis)+axis+0.f;};
            float x=middle(s.center.x,b.pivot.x),z=middle(s.center.z,b.pivot.z);
            float width=fabsf(s.size.x),depth=fabsf(s.size.z),height=fabsf(s.size.y);
            if(side&1){float u=x;x=-z;z=u;swap(width,depth);}
            if(side&2){x=-x;z=-z;}
            if(p.motion||width>r.maxWidth)return false;
            Platform q=p;
            q.lo=x-width*.5f;q.hi=x+width*.5f;q.depth=z;
            q.base=middle(s.center.y,b.pivot.y)+height*.5f;q.y=q.base+0.f;
            q.height=uint8_t(roundf(height*16));
            q.thickness=uint16_t(roundf(depth*32));
            q.kind=s.face[side];q.flags&=32767;
            if(memcmp(&q,&p,sizeof q))return false;
        }
    }
    return true;
}
// Do not change any offsets in Local. An older projection set can
// still be read by rebuilding the split when entering a rotating room.
template<class R>static auto splitContacts(const R& r,Local& m,int)
    ->decltype(void(r.rotatingStart[0])){
    require(m.movable[4]<=65535,"Contact index too large");
    for(unsigned j=0;j<4;++j){
        auto start=r.rotatingStart[j];
        require(start>=m.movable[j]&&start<=m.movable[j+1],"Contact split");
        m.movable[j]|=start<<16;
    }
    m.flags|=Local::Split;
}
template<class R>static void splitContacts(const R&,Local&,long){}
// A vertical pivot turns its entire stack about Y. As in GetRotatedFace,
// a flush block above a TopOnly tile hides that joint, even if the upper
// face has no floor. Never join separate mechanisms or a moving platform
// to the scenery. Bake the local face too, so syncBodies keeps it on turns.
static void pivotJoints(Room& r){
    auto unit=[](const Platform& t){
        return t.shape()&&!t.motion&&!t.thin()&&!t.harmful()&&!t.maskOnly()&&
               t.height==16&&t.thickness==32&&t.hi-t.lo==1;
    };
    for(unsigned side=0;side<4;side++){
        auto plane=r.supports(side);
        for(unsigned k=r.movingRange[side];k<r.movingRange[side+1];k++){
            auto& p=r.platforms[r.movable[k]];
            if(p.kind!=1||!unit(p))continue;
            auto& shape=r.shapes[p.shape()-1];
            auto actor=r.bodies[shape.body].actor;
            if(actor!=Pivot&&actor!=RotatingGroup)continue;
            for(const auto& q:plane.contacts(p.lo+.5f,p.lo+.5f)){
                if(q.kind==3||q.lo!=p.lo||q.bottom()!=p.y||q.depth!=p.depth||!unit(q)||
                   r.shapes[q.shape()-1].body!=shape.body)continue;
                p.kind=shape.face[side]=2;
                break;
            }
        }
    }
}
static void tables(Room& r,Buffer& buf,Listing& l){
    pivotJoints(r);
    auto h=l.info=r.info;
    Local m{};
    copy_n(r.movingRange,5,m.movable);
    m.planes=r.planeCount;m.roofCount=r.roofCount;m.warpTarget=r.warpTarget;
    m.bodies=r.bodyCount;m.shapes=r.shapeCount;m.actions=r.actionCount;m.beams=r.beamCount;
    m.minimumY=r.minimumY;m.maxWidth=r.maxWidth;m.flyover=r.flyover;m.gateOrigin=r.gateOrigin;
    m.sky=r.sky;m.flags=(r.initialClimbs.data?Local::Mobile:0)|(r.cascade.data?Local::Water:0);
    if(projectedContacts(r))m.flags|=Local::Projected;
    if(r.hubGate())m.flags|=Local::Gates;
    splitContacts(r,m,0);
    copy_n(r.views,4,m.views);
    buf.put(&m);
    buf.put(r.platforms,h.platforms);buf.put(r.movable,m.movable[4]);
    buf.put(r.clips,h.clips);buf.put(r.frames,h.frames);
    buf.put(r.climbs,h.climbs);buf.put(r.initialClimbs,(m.flags&Local::Mobile)?h.climbs:0);
    buf.put(r.sprites,h.sprites);buf.put(r.passages,h.location==AreaCrypt?Room::CryptCount:0);
    buf.put(r.motions,h.motions);buf.put(r.beams,m.beams);buf.put(r.planes,m.planes);
    buf.put(r.profiles,r.profileCount());buf.put(r.bodies,m.bodies);buf.put(r.shapes,m.shapes);
    buf.put(r.actions,m.actions);buf.put(r.regions,r.regionCount());buf.put(r.roofs,m.roofCount);
    if(r.cascade.data)buf.put(r.cascade.data);
    // Keep the diorama available to both projections. There is no
    // extra ROM access on a turn or on a moving cloud.
    if(r.hubGate()){buf.pad(512);buf.put(&gates);}
    l.size=buf.pad(512);
    require(l.size<Reserve,"Room tables too large");
}
#include "quantum_ds.hpp"
#include "cascade_ds.hpp"
#include "sky_ds.hpp"
struct SceneArt : Painter {
    QuantumArt quantum;
    Batch cascadeWall;
    double cs,sn;
    SceneArt(const Room& r,FILE* mesh,FILE* atlas):Painter(r,mesh,atlas,32,32){
        quantum.load(*this,atlas);
        cascadeWall=closedWaterfall(*this);
    }
    // Render a separate transparent layer for each moving instance.
    // Origins use signed screen coordinates in the authored world.
    void drawLayer(unsigned object,const vector<Batch>& batches,vector<Stamp>& stamps,Buffer& data){
        int l=32767,t=32767,b=-32767,r=-32767;
        auto at=[&](const Batch& batch,unsigned n){
            unsigned i=batch.page*PageSize+ix.at(n);
            auto& a=v.at(i);
            Point p=point(i,16);
            p.x=(cs*a.x-sn*a.z)*.25;p.y=-.25*a.y;
            p.d=(sn*a.x+cs*a.z)*.25+((batch.mask&0x100)?.25:0);
            return p;
        };
        for(auto& batch:batches)for(unsigned j=batch.start;j<batch.start+batch.count;j++){
            auto p=at(batch,j);
            l=min(l,int(floor(p.x)));r=max(r,int(ceil(p.x)));t=min(t,int(floor(p.y)));b=max(b,int(ceil(p.y)));
        }
        if(l>=r||t>=b)return;
        // Bound host scratch memory even for the pyramid and tall shafts.
        l&=-32;t&=-32;
        for(int top=t;top<b;top+=1024)for(int left=l;left<r;left+=1536){
            width=min(1536,(r-left+31)&-32);height=min(1024,(b-top+31)&-32);
            canvas.assign(width*height,0);depth.assign(width*height,-1e9);
            for(auto& batch:batches){
                auto vertex=[&](unsigned j){auto p=at(batch,j);p.x-=left;p.y-=top;return p;};
                for(unsigned j=batch.start;j<batch.start+batch.count;j+=3)
                    triangle(vertex(j),vertex(j+1),vertex(j+2));
            }
            for(int y=0;y<height;y+=32)for(int x=0;x<width;x+=32){
                Tile tile{};
                bool ink=false;
                fill_n(tile.depth,Pixels/4,int16_t(-32768));
                for(unsigned j=0;j<32;j++)for(unsigned i=0;i<32;i++){
                    int k=(y+j)*width+x+i;
                    if(!canvas[k])continue;
                    ink=true;tile.colors[j*32+i]=canvas[k];
                    auto& z=tile.depth[j/2*16+i/2];z=max(z,int16_t(round(depth[k])));
                }
                if(!ink)continue;
                // Spend the extra search time on the host. A DS turn
                // still reads one independent LZ4 block per visible tile.
                char tmp[LZ4_COMPRESSBOUND(sizeof(Tile))],small[sizeof tmp];
                int n=LZ4_compress_default((const char*)&tile,tmp,sizeof tile,sizeof tmp);
                require(n>0,"tile compression");
                int hc=LZ4_compress_HC((const char*)&tile,small,sizeof tile,sizeof small,9);
                auto src=tmp;
                if(hc>0&&hc<n){src=small;n=hc;}
                stamps.push_back({int16_t(x+left),int16_t(y+top),uint16_t(object),uint16_t(n),data.put(src,n)});
            }
        }
    }
    void view(unsigned a,Sheet& sheet,Buffer& buf,bool sky=false,bool mid=false){
        double radians=(a+(mid?.5:0))*2*M_PI/Views;
        cs=cos(radians);sn=sin(radians);
        if(fabs(cs)<1e-10)cs=0;
        if(fabs(sn)<1e-10)sn=0;
        auto& h=room.info;
        map<unsigned,vector<Batch>> groups;
        int mask=(mid||a%3?16:1)<<(a/3);
        for(unsigned j=0;j<h.batches;j++){
            auto b=room.batches[j];
            if(b.object>=GoldMesh&&b.object<Lid)continue;
            // render.cpp lifts the painted face from the statues as
            // the stars appear, leaving the stone mesh in place.
            if(sky&&(b.mask&0x100))continue;
            if(!(b.mask&mask)&&b.object<Dynamic&&!(b.object>0&&b.object<=h.portals))continue;
            if(b.object>=Recess&&b.object<HeartMesh)b.object=0;
            if((b.mask&0x100)&&b.object<=h.portals)b.object=0;
            groups[b.object].push_back(b);
        }
        for(unsigned i=0;i<h.walls;i++){
            Wall w=room.walls[i];
            if(w.nx*sn+w.nz*cs>.001)groups[0].push_back({{},{},h.indices+i*6,6,0,0,0});
        }
        if(h.location==AreaQuantum)quantum.append(groups[0],sn,cs);
        if(cascadeWall.count&&cs<-.001)groups[ClosedCascade].push_back(cascadeWall);
        Buffer data;vector<Stamp> stamps;
        for(auto& pair:groups)drawLayer(pair.first,pair.second,stamps,data);
        sheet.start=buf.pad(512);sheet.count=stamps.size();
        for(auto& s:stamps)s.offset+=stamps.size()*sizeof(Stamp);
        buf.put(stamps.data(),stamps.size());
        buf.put(data.data(),data.size());
        sheet.bytes=buf.pad(512)-sheet.start;
        require(sheet.count*sizeof(Stamp)+512<Reserve,"too many stamps");
    }
    // Rotate the supplied mesh at export time. The two sets cover the
    // diagonal spin above Gomez and the aligned orbit during the gift.
    void wideTemple(Buffer& buf,Vec3 center){
        TempleViews views{};
        views.magic=TempleViews::Magic;
        Buffer image;
        constexpr int scale=TempleViews::Scale;
        auto edge=[](int k){return (k*scale+512)>>10;};
        auto pixel=[](float f){return int(f*16+(f<0?-.5f:.5f));};
        auto& listing=indexFile.levels[Elders];
        unsigned largest=0;
        for(unsigned a=0;a<Views;a++){
            auto& out=views.side[a];
            float angle=a*.5235987756f;
            out.left=pixel(cosf(angle)*center.x-sinf(angle)*center.z)-128;
            out.top=-pixel(center.y)-96;
            Buffer scratch;
            Sheet sheet{};
            view(a,sheet,scratch,true);
            largest=max(largest,listing.view[a].bytes);
            views.stone[a]=sheet;
            views.stone[a].start=image.pad(512);
            image.put(scratch.data()+sheet.start,sheet.bytes);
            vector<Pixel> ink(256*192);
            vector<int16_t> depth(256*192);
            auto stamps=reinterpret_cast<const Stamp*>(scratch.data()+sheet.start);
            for(unsigned k=0;k<sheet.count;k++){
                const auto& t=stamps[k];
                require(t.object==0,"ELDERS shot requires static masonry");
                int u=t.x-out.left,v=t.y-out.top;
                int x0=128+edge(u-128),x1=128+edge(u-96);
                int y0=96+edge(v-96),y1=96+edge(v-64);
                if(x1<=0||y1<=0||x0>=256||y0>=192)continue;
                int sx=8192/(x1-x0),sy=8192/(y1-y0);
                Tile tile{};
                require(LZ4_decompress_safe(reinterpret_cast<const char*>(scratch.data()+sheet.start+t.offset),
                    reinterpret_cast<char*>(&tile),t.bytes,sizeof tile)==int(sizeof tile),"ELDERS tile");
                for(int y=max(0,y0);y<min(y1,192);y++){
                    int row=((y-y0)*sy+sy/2)>>8;
                    for(int x=max(0,x0);x<min(x1,256);x++){
                        int col=((x-x0)*sx+sx/2)>>8;
                        unsigned i=256*y+x;
                        ink[i]=tile.colors[32*row+col];
                        depth[i]=tile.depth[16*(row>>1)+(col>>1)];
                    }
                }
            }
            out.begin=image.pad();
            for(unsigned i=0;i<ink.size();){
                if(!ink[i]){++i;continue;}
                unsigned start=i;
                do ++i;while(i<ink.size()&&ink[i]);
                TempleViews::Run pair{uint16_t(start),uint16_t(i-start)};
                image.put(&pair);
                image.put(ink.data()+start,i-start);
                image.put(depth.data()+start,i-start);
            }
            out.end=image.pad();
            require(out.end>out.begin,"ELDERS empty side");
        }
        views.bytes=image.pad(512);
        // Keep 96 tiles available at non-scripted camera positions.
        require(listing.view[0].start+largest+128*sizeof(Tile)+views.bytes+210000<Reserve,
                "ELDERS wide shot memory budget");
        fprintf(stderr,"ELDERS 12 views %u bytes, peak %u\n",views.bytes,largest);
        reinterpret_cast<Local*>(buf.data())->flags|=Local::Temple;
        buf.pad(512);
        buf.put(image.data(),image.size());
        buf.put(&views);
        buf.pad(512);
    }
    void ceremony(Buffer& buf){
        // Preserve the translucent strips, which would otherwise be
        // flattened to the one-bit cutout alpha used by world sprites.
        RitualAtlas ritual{};
        for(int i=0;i<2;i++){
            auto& f=room.frame(room.sprites[10+i].idle,0);
            for(unsigned x=0;x<128;x++)
                ritual.beam[i][x]=texel(f.x+((x*2+1)*f.w>>8),f.y+f.h/2)&255;
        }
        Vec3 center=room.info.spawn;center.y+=8.46875f;
        Vec3 normal=Room::unproject(room.side,0,0,1);
        StarField::project({center,normal.x,normal.z,2,1,0},
            [&](float a,float b,float y,float,Vec3 color,float strength,float){
                int u=lround(128+.4f*(a+b)),v=lround(96-.8f*y);
                if(unsigned(u)>=256||unsigned(v)>=192||ritual.count>=1024)return;
                float z=255*strength;
                ritual.stars[ritual.count++]={uint8_t(u),uint8_t(v),rgb(color.x*z,color.y*z,color.z*z)};
            });
        wideTemple(buf,center);
        buf.put(&ritual);
        indexFile.hexa=buf.pad(512);
        for(unsigned i=0;i<3*HexSteps;i++){
            // Keep the falling fez at the resolution of the zoomed-in shot.
            bool hat=i>=2*HexSteps;
            width=height=hat?HatSize:HexSize;
            float a=float(2*M_PI)*(i%HexSteps)/HexSteps;
            auto pose=i<HexSteps?CubePose::receiver(a):CubePose::aligned();
            canvas.assign(width*height,0);depth.assign(width*height,-1e9);
            for(unsigned k=0;k<room.info.batches;k++){
                auto& b=room.batches[k];
                if(b.object!=(hat?HatMesh:Hexahedron))continue;
                auto corner=[&](unsigned j){
                    unsigned id=b.page*PageSize+ix.at(j);
                    auto p=point(id,16);auto& raw=v.at(id);
                    auto w=pose.rotate({raw.x*.25f,raw.y*.25f,raw.z*.25f});
                    if(hat)w={raw.x-8.f,raw.y+26.f,raw.z-8.f};
                    float spin=i<HexSteps?0:a;
                    p.x=width*.5+w.x*cosf(spin)+w.z*sinf(spin);
                    p.y=height*.5-w.y;
                    p.d=w.z*cosf(spin)-w.x*sinf(spin);
                    return p;
                };
                for(unsigned j=b.start;j<b.start+b.count;j+=3)
                    triangle(corner(j),corner(j+1),corner(j+2));
            }
            auto filled=count_if(canvas.begin(),canvas.end(),[](auto p){return p!=0;});
            require(filled>(hat?64:256),hat?"Missing falling hat":"Missing hexahedron");
            buf.put(canvas.data(),canvas.size());
        }
    }
    void skyData(Buffer& buf,Listing& l){
        SkyAsset sky{};
        SkyBuilder layers;
        auto skyPixel=[&](unsigned u,unsigned v){
            if(quantum.sky.empty())return texel(u,v);
            return quantum.sky.at((v&~7u)*512+(u&~7u)*8+spread(u)+2*spread(v));
        };
        vector<CloudSpan> spans;
        bool found=false;
        unsigned next=0;
        for(unsigned j=0;j<room.info.sprites;++j){
            auto& obj=room.sprites[j];
            if(obj.type==Stars)sky.stars=1;
            if(obj.type==SkyLayer)layers.layer(obj,room.frame(obj.idle,0),skyPixel);
            if(obj.type==Sky){
                found=true;sky.changing=obj.id!=0;
                auto& f=room.frame(obj.idle,0);
                for(int h=0;h<24;++h)for(int y=0;y<8;++y)
                    sky.color[h][y]=texel(f.x+h*f.w/24,f.y+y*f.h/8)>>8;
                if(obj.walk!=obj.idle){
                    auto& tint=room.frame(obj.walk,0);
                    for(int i=0;i<24;i++)layers.header.tint[i]=texel(tint.x+i*tint.w/24,tint.y)>>8;
                }
            }
            if(obj.type!=Cloud)continue;
            auto& f=room.frame(obj.idle,0);
            require(next<8&&f.w<=256&&f.h<=256,"cloud mask");
            auto& q=sky.mask[next++];
            q.width=f.w;q.height=f.h;q.begin=spans.size();
            for(unsigned y=0;y<f.h;y++){
                auto alpha=[&](unsigned x){return ((texel(f.x+x,f.y+y)&255)*15+127)/255;};
                for(unsigned x=0;x<f.w;){
                    unsigned a=alpha(x),start=x++;
                    while(x<f.w&&alpha(x)==a)++x;
                    if(a)spans.push_back({uint8_t(y),uint8_t(start),uint8_t(x-1),uint8_t(a)});
                }
            }
            require(spans.size()<=CloudRuns,"sky buffer");
            q.end=spans.size();
        }
        if(found){
            l.weather=buf.pad(512);
            buf.put(&sky);buf.put(spans.data(),spans.size());
            layers.pack(buf,sky,room);
            memcpy(buf.data()+l.weather,&sky,sizeof(sky));
            buf.pad(512);
        }
    }
    void sprites(Buffer& buf,Listing& l){
        vector<Graphic> refs(room.info.frames);
        auto bake=[&](unsigned clip,bool optic=false){
            if(clip>=room.info.clips)return;
            auto& seq=room.clips[clip];
            for(unsigned j=seq.begin;j<seq.begin+seq.count;++j){
                auto& f=room.frames[j];
                if(refs[j].w||(!optic&&f.w*f.h>16384)||f.w>256||f.h>256)continue;
                unsigned width=optic?160:f.w,height=optic?160:f.h;
                vector<Pixel> ink;
                for(unsigned y=0;y<height;y++)for(unsigned x=0;x<width;x++){
                    auto c=texel(f.x+(x*f.w+f.w/2)/width,f.y+(y*f.h+f.h/2)/height);
                    ink.push_back((c&255)<128?0:rgb(c>>24,(c>>16)&255,(c>>8)&255));
                }
                refs[j]={buf.put(ink.data(),ink.size()),uint16_t(width),uint16_t(height)};
            }
        };
        if(room.info.location==Village)bake(LetterTube);
        for(unsigned i=0;i<room.info.sprites;i++){
            auto& s=room.sprites[i];
            if(s.type!=Decoration&&s.type!=Npc&&s.type!=EffectSprite)continue;
            if(s.type==EffectSprite&&s.id>=21&&s.id<=23){
                bake(s.idle,true);bake(s.walk,true);bake(s.talk,true);continue;
            }
            bake(s.idle);
            // The owl NPC switches to the flight effect for takeoff,
            // flight and landing. Those last two clips are not listed
            // on the NPC itself. The call uses effect 18's idle clip.
            if(s.type==EffectSprite&&s.id==17){bake(s.walk);bake(s.talk);}
            // The body animation uses two different clips, even though
            // these effects are never played by a walking actor. The
            // explosion flare is additive, so keep its black background.
            if(s.type==EffectSprite&&(s.id==15||s.id==16)){
                bake(s.walk);
                const auto& clip=room.clips[s.walk];
                require(clip.count>0,"Missing body effect");
                for(unsigned n=0;n<clip.count;++n){
                    const auto& frame=refs[clip.begin+n];
                    require(s.id==15?(frame.w==64&&frame.h==64):
                            (frame.w==16&&frame.h==32),"Unexpected effect size");
                }
            }
            if(s.type==Decoration){
                const auto& plane=room.planes[s.id>>24];
                auto actor=plane.actor();
                if(actor==46||actor==47)bake(s.walk); // spray at the waterline
                if(!plane.billboard()){
                    const auto* q=plane.rotation;
                    float nx=2*q[1]*q[3],nz=1-2*q[1]*q[1];
                    require(fabsf(q[0])+fabsf(q[2])<.0001f&&fabsf(nx*nz)<.0001f&&
                            fabsf(nx*nx+nz*nz-1)<.0001f,"Non-axial decoration");
                }
                if(plane.repeat()&&actor!=79){
                    // The DS represents an upright, tiled plane by its
                    // horizontal axis. Reject assets that require a tilt.
                    require((actor==0||actor==46||actor==47)&&
                            (plane.flags&255u)==unsigned(8+plane.doubleSided())&&
                            fabsf(plane.rotation[0])+fabsf(plane.rotation[2])<.0001f&&
                            fabsf(1-2*plane.rotation[1]*plane.rotation[1])*
                                fabsf(2*plane.rotation[1]*plane.rotation[3])<.0001f,
                            "Non-axial repeated plane");
                    for(auto clip:{s.idle,s.walk})for(unsigned f=0;f<room.clips[clip].count;f++){
                        auto& cel=room.frame(clip,f);
                        require(cel.w&&cel.w<=32&&(cel.h==8||cel.h==16||cel.h==32)&&
                                (clip!=s.idle||fabsf(s.speed*16-cel.h)<.001f),
                                "Unrepresentable repeated cel");
                    }
                }
            }
            if(s.type==Npc){
                bake(s.talk);bake(s.walk);
                if(s.patrol())for(auto clip:room.profiles[s.patrol()-1].clip)if(clip)bake(clip);
            }
        }
        l.assets=buf.put(refs.data(),refs.size());
    }
};
#include "scope.hpp"
#include "island_ds.hpp"
static void convert(unsigned i,Buffer& buf,Buffer& meta){
    auto name=dir+"/"+sceneFiles[i];
    auto file=openFile(name+".bin","rb"),atlas=openFile(i?name+"-atlas.bin":dir+"/atlas.bin","rb");
    Room room;
    require(room.read(file.get())&&room.info.location==i,"Room mismatch");
    auto& l=indexFile.levels[i];
    tables(room,buf,l);
    meta.put(room.doors,l.info.portals);meta.put(room.items,l.info.items);
    meta.put(room.secrets,l.info.secrets);meta.put(room.tunnels,l.info.tunnels);
    static mutex decoder;
    unique_lock<mutex> lock(decoder);
    islandView(room,buf,l);
    SceneArt art(room,file.get(),atlas.get());
    lock.unlock();
    art.sprites(buf,l);
    for(unsigned a=0;a<Views;a++){
        art.view(a,l.view[a],buf);
        require(l.size+512+l.view[a].count*sizeof(Stamp)<=Reserve,"Room index too large");
    }
    perspective(art,l,buf,decoder);
    islandBudget(l,buf);
    art.skyData(buf,l);
    if(i==Elders)art.ceremony(buf);
}
// Two sides of nine maps, sixteen printed pages and 12 x 12 orientations
// of each of the four original meshes. One 64 x 64 picture fits in 8 KiB.
static void treasures(){
    auto nav=openFile(dir+"/navigation.bin","rb");
    unsigned h[3];Sequence parts[12];struct Rect {uint16_t x,y,w,h;} tiles[15];
    auto read=[&](void* p,size_t size){require(fread(p,size,1,nav.get())==1,"navigation.bin");};
    read(h,sizeof h);read(parts,sizeof parts);read(tiles,sizeof tiles);
    require(h[0]==0x394d4e46&&h[1]<65536&&h[2]<150000,"navigation");
    Room room;room.info.atlas=1024;
    Painter art(room,64,64);
    art.v.resize(h[1]);art.ix.resize(h[2]);
    read(art.v.data(),h[1]*sizeof(Vertex));read(art.ix.data(),h[2]*2);
    require(!fseek(nav.get(),256*512,SEEK_CUR),"weather");
    vector<uint16_t> atlas(1024*1024),paper(512*256);
    read(atlas.data(),atlas.size()*2);read(paper.data(),paper.size()*2);
    auto sample=[&](bool book,unsigned x,unsigned y){
        unsigned off=((y/8)*(book?64:128)+x/8)*64+spread(x)+2*spread(y);
        unsigned c=(book?paper:atlas).at(off);
        return Pixel(c&1?0x8000|(c>>11)|((c>>1)&992)|((c<<9)&31744):0);
    };
    indexFile.treasures=resident.pad(512);
    for(unsigned i=0;i<34;i++){
        unsigned x=i<2?tiles[1+2*i].x:i<18?((i-2)%4)*64:256+((i-18)/8*2+(i&1))*64;
        unsigned y=i<2?tiles[1+2*i].y:i<18?((i-2)/4)*64:((i-18)/2%4)*64;
        for(unsigned j=0;j<4096;j++)art.canvas[j]=sample(i>=2,x+j%64,y+j/64);
        resident.put(art.canvas.data(),4096);
    }
    for(unsigned c:atlas)art.tex.push_back(((c>>11)*255/31<<24)|(((c>>6)&31)*255/31<<16)|
                                         (((c>>1)&31)*255/31<<8)|((c&1)*255));
    for(int id=0;id<4;id++)for(int tilt=0;tilt<12;tilt++)for(int yaw=0;yaw<12;yaw++){
        auto seq=parts[id+6];
        fill(art.depth.begin(),art.depth.end(),-1e9);fill(art.canvas.begin(),art.canvas.end(),0);
        double a=yaw*M_PI/6,b=tilt*M_PI/6;
        auto vertex=[&](unsigned j){
            unsigned i=art.ix.at(j);auto v=art.v.at(i);
            auto p=art.point(i,1);
            double x=v.x-(id==2?16:26),y=v.y+(id==2?12:26),z=v.z-(id==2?16:26);
            double dz=y*sin(b)+z*cos(b),scale=id==2?.43:.52;
            p.x=32+scale*(x*cos(a)+dz*sin(a));p.y=32-scale*(y*cos(b)-z*sin(b));p.d=dz*cos(a)-x*sin(a);
            return p;
        };
        for(unsigned j=seq.begin;j<seq.begin+seq.count;j+=3)
            art.triangle(vertex(j),vertex(j+1),vertex(j+2));
        resident.put(art.canvas.data(),4096);
    }
    // Reuse the two original navigation models. Align their projections
    // with the rotating cell centres in finalModel, before colour inversion.
    require(resident.size()==indexFile.treasures+EndCells,"inventory count");
    art.width=art.height=CellWidth;
    for(unsigned frame=0;frame<CellSteps;frame++)for(unsigned id:{1u,2u}){
        float yaw=frame*float(2*M_PI)/CellSteps+float(M_PI/2);
        auto seq=parts[id];
        fill(art.depth.begin(),art.depth.end(),-1e9);fill(art.canvas.begin(),art.canvas.end(),0);
        auto corner=[&](unsigned j){
            unsigned i=art.ix.at(j);auto q=art.v.at(i);
            auto p=art.point(i,1);
            float a=(q.x-q.z)*.1767766953f,b=(q.x+q.z)*.1767766953f;
            float y=q.y*.25f*.816496581f-b*.577350269f,z=q.y*.25f*.577350269f+b*.816496581f;
            p.x=CellWidth*.5f+a*cosf(yaw)+z*sinf(yaw);
            p.y=CellWidth*.5f-y;p.d=z*cosf(yaw)-a*sinf(yaw);
            return p;
        };
        for(unsigned j=seq.begin;j<seq.begin+seq.count;j+=3)
            art.triangle(corner(j),corner(j+1),corner(j+2));
        require(count_if(art.canvas.begin(),art.canvas.begin()+CellWidth*CellWidth,
                         [](auto c){return c!=0;})>100,"rebuild cell");
        resident.put(art.canvas.data(),CellWidth*CellWidth);
    }
    require(resident.size()==indexFile.treasures+EndNoise,"cell frames");
    auto file=openFile(dir+"/glitch.bin","rb");
    vector<uint32_t> noise(512*512);
    require(fread(noise.data(),4,noise.size(),file.get())==noise.size(),"glitch");
    vector<Pixel> sheet;
    for(int y=2;y<512;y+=4)for(int x=2;x<512;x+=4){
        uint32_t v=noise[(y&~7)*512+(x&~7)*8+spread(x)+2*spread(y)];
        sheet.push_back((v&255)<128?0:rgb(v>>24,(v>>16)&255,(v>>8)&255));
    }
    resident.put(sheet.data(),sheet.size());
}
#include "campaign_turns.hpp"
int main(int argc,char** argv){
    if(argc==5&&string(argv[1])=="--turns"){
        dir=argv[2];makeTurnBank(argv[3],argv[4]);return 0;
    }
    require(argc>=3&&argc<=5,"Campaign DATA output [lens.bin [walk.bin]]");
    if(argc==5)vantage::readStops(argv[4]);
    if(argc>=4&&string(argv[1])=="--walls"){
        dir=argv[2];
        unsigned i=0;
        while(i<LocationCount&&string(sceneFiles[i])!=argv[3])++i;
        require(i<LocationCount&&i!=AreaQuantum,"Missing outdoor scene");
        auto name=dir+"/"+sceneFiles[i];
        auto file=openFile(name+".bin","rb"),atlas=openFile(name+"-atlas.bin","rb");
        Room room;
        require(room.read(file.get())&&room.info.location==i&&room.outside(),"Room mismatch");
        SceneArt art(room,file.get(),atlas.get());
        Buffer buf;Listing listing{};mutex decoder;
        perspective(art,listing,buf,decoder,true);
        return 0;
    }
    if(argc>=4)lensFile=argv[3];
    dir=argv[1];
    indexFile.magic=Magic;
    gateImages(dir);
    resident.resize(sizeof(Index));
    resident.put(&IslandPack);
    auto story=openFile(dir+"/story.bin","rb");
    Story script{};require(script.read(story.get()),"story");

    auto panel=openFile(dir+"/panel.bin","rb");
    static Panel ui{};require(ui.read(panel.get()),"panel");
    auto paper=stationery(ui,script);
    indexFile.letter=resident.put(ui.text(Label::GEEZER_LETTER),160);
    sort(ui.glyphs,ui.glyphs+ui.count,[](auto& a,auto& b){return a.code<b.code;});
    indexFile.letters=resident.put(ui.glyphs,ui.count);indexFile.letterCount=ui.count;
    require(gomez.load(dir.c_str()),"gomez");
    auto file=openFile(dir+"/gomez.bin","rb");
    unsigned h[5];require(fread(h,4,5,file.get())==5,"gomez header");
    indexFile.cels=h[2];
    Hero hero{};
    memcpy(hero.palette,gomez.palette,sizeof hero.palette);
    memcpy(hero.ranges,gomez.ranges,sizeof hero.ranges);
    memcpy(hero.times,gomez.duration,sizeof hero.times);
    indexFile.hero=resident.put(&hero);
    resident.put(gomez.cels,h[2]);
    vector<Buffer> meta(LocationCount);
    atomic<unsigned> next{0};
    mutex writing;
    vector<thread> pool;
    unsigned jobs=5;
    if(auto option=std::getenv("FEZ_EXPORT_JOBS")){
        char* end=nullptr;
        long n=std::strtol(option,&end,10);
        require(n>=1&&n<=LocationCount&&!*end,"Invalid FEZ_EXPORT_JOBS");
        jobs=unsigned(n);
    }
    for(unsigned i=0;i<jobs;i++)pool.emplace_back([&]{
        while(true){
            auto n=next++;
            if(n>=LocationCount)break;
            try{
                Buffer chunk;
                convert(n,chunk,meta[n]);
                string path=string(argv[2])+"."+to_string(n);
                ofstream stream(path,ios::binary);
                stream.write((const char*)chunk.data(),chunk.size());
                require(bool(stream),"writing scene");
                lock_guard<mutex> lock(writing);
                auto& l=indexFile.levels[n];
                cout<<n<<" "<<sceneFiles[n]<<" "<<chunk.size()<<" "<<l.size<<" "<<l.view[0].count<<" "<<l.faces<<" "<<l.patterns<<endl;
            }catch(const exception& e){cerr<<sceneFiles[n]<<": "<<e.what()<<endl;exit(1);}
        }
    });
    for(auto& p:pool)p.join();
    for(unsigned i=0;i<LocationCount;i++)indexFile.levels[i].fixed=resident.put(meta[i].data(),meta[i].size());
    unsigned rifts=resident.pad(512);
    resident.resize(rifts+512);
    riftImages(dir,resident,rifts);
    indexFile.fixedBytes=resident.size();
    require(indexFile.fixedBytes<=112*1024,"Resident DS data");
    resident.put(gomez.pixels,h[3]);
    resident.pad(512);indexFile.script=resident.put(&script);
    treasures();
    auto starFile=openFile(dir+"/stars.bin","rb");
    vector<uint32_t> raw(512*256);
    require(fread(raw.data(),4,raw.size(),starFile.get())==raw.size(),"Star field");
    vector<NightPoint> stars;
    for(int y=0;y<256;y++)for(int x=0;x<512;x++){
        auto v=raw[(y&~7)*512+(x&~7)*8+spread(x)+2*spread(y)]>>8;
        if(v)stars.push_back({uint16_t(x),uint8_t(y),uint8_t((v>>16)>128)});
    }
    require(stars.size()<=1024,"Star count");
    indexFile.stars=resident.put(stars.data(),stars.size());indexFile.starCount=stars.size();
    vector<Pixel> base;
    vector<uint8_t> reveal;
    for(unsigned c:paper){base.push_back(Pixel(c));reveal.push_back(c>>16);}
    indexFile.stationery=resident.put(base.data(),base.size());
    resident.put(reveal.data(),reveal.size());
    unsigned size=resident.pad(512);
    ofstream dest(argv[2],ios::binary);
    dest.seekp(size);
    for(unsigned i=0;i<LocationCount;i++){
        auto& l=indexFile.levels[i];l.local=size;
        string path=string(argv[2])+"."+to_string(i);
        ifstream part(path,ios::binary);dest<<part.rdbuf();
        require(bool(dest),"write failed");
        size=dest.tellp();
        remove(path.c_str());
    }
    memcpy(resident.data(),&indexFile,sizeof indexFile);
    dest.seekp(0);dest.write((const char*)resident.data(),resident.size());require(bool(dest),"header");
    cout<<"156 rooms, "<<size<<" bytes, resident "<<indexFile.fixedBytes<<" bytes, "<<h[2]<<" character frames"<<endl;
}
