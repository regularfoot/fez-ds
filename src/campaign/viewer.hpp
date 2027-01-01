#pragma once
#include "footing_ds.hpp"
#include "surfaces.hpp"
#include "packed.hpp"
#include "tile_decode.hpp"
#include "projection.hpp"
#include "reward.hpp"
#include "gate_view.hpp"
#include "weather.hpp"
#include "water_ink.hpp"
#include "cascade.hpp"
#include "streams.hpp"
#include "residents.hpp"
namespace campaign {
static constexpr Pixel rgb8(unsigned c){return 0x8000|((c>>19)&31)|((c>>6)&992)|((c<<7)&31744);}
static int px(float x){return int(x*16+(x<0?-.5f:.5f));}
struct Viewer {
    Pixel pixels[256*192];
    int16_t depth[256*192];
    float co,si;
    int left,top;
    int sceneScale=1024;
    static int scaleEdge(int k,int scale){return (k*scale+512)>>10;}
    int sceneX(Vec3 p)const{return 128+scaleEdge(x(p)-128,sceneScale);}
    int sceneY(Vec3 p)const{return 96+scaleEdge(y(p)-96,sceneScale);}
    // Rendering a side view uses one fallback tile and one compressed
    // input block. Entering first-person mode replaces the tile cache
    // entirely. Its resident cels may occupy these same bytes until exit.
    struct Tiles {
        alignas(4) Tile raw;
        alignas(4) uint8_t input[sizeof(Tile)+64];
    };
    // The effect list stores up to 256 simultaneous breakable poses.
    static_assert(sizeof(Residents)<=8192);
    union {
        Tiles tiles;
        Residents residents;
        // Only used in side view, after terrain. The hero can still
        // reuse the previous frame in bytes, even through a long fuse.
        Flare::Flash flashes[256];
    };
    unsigned celId;
    // Shared scratch: player indices, opening directory, water or
    // stream upload. A water cel (96x32 or 128x24) uses 3072 bytes.
    alignas(4) uint8_t bytes[4096];
    union {
        alignas(4) Pixel sprite[16384];
        projection::FaceRows dotRows;
    };
    unsigned gemFrame=~0u;
    int across(Vec3 p)const{return px(co*p.x-si*p.z);}
    int x(Vec3 p)const{return across(p)-left;}
    int y(Vec3 p)const{return -px(p.y)-top;}
    int z(Vec3 p)const{return px(si*p.x+co*p.z);}
    void point(int u,int v,int d,Pixel c){
        if(unsigned(u)>=256||unsigned(v)>=192||!c)return;
        unsigned at=v*256+u;
        if(d>=depth[at]){pixels[at]=c;depth[at]=d;}
    }
    Weather sky;
    void background(const Game& g){
        scanline::fill(depth,0x80808080u,192);
        sky.draw(pixels,g,co,si,left,top);
    }
    // A settled bridge or rotor keeps its colour and signed depth in the
    // unused end of the tile pool. Use the actual, unquantised transform
    // and allocate only its bounding box. The buffers move with the camera.
    struct Layer {
        Pixel color[256*192];
        int16_t depth[256*192];
    };
    struct CachedObject {
        unsigned begin,count;
        Basis model;
        int x,y,w,h;
        bool ready;
        unsigned offset,capacity;
    } object{},rotors[24]{};
    unsigned allocated=0;
    void clearParts(){
        allocated=0;object={};
        for(auto& part:rotors)part={};
    }
    static void raster(const Basis& b,unsigned j,unsigned end,Pixel* color,int16_t* z,int stride=256){
        while(j<end){
            int axis=bank.pieces[j].axis;
            Surface surface;
            bool lit=surface.setup(b,axis);
            do{
                if(lit)surface.render(b,bank.pieces[j],color,z,stride);
                ++j;
            }while(j<end&&bank.pieces[j].axis==axis);
        }
    }
    bool reuse(Basis b,unsigned first,unsigned end,unsigned slot=0){
        unsigned base=bank.poolEnd();
        auto& m=slot?rotors[slot-1]:object;
        if(!slot&&end-first<m.count)return false;
        b.offset[0]+=left*4096;b.offset[1]+=top*4096;
        if(!m.count||first!=m.begin||memcmp(&m.model,&b,sizeof b)){
            // Draw the first frame directly. Keep rotating mechanisms on
            // that path until their transform is unchanged for two frames.
            m={first,end-first,b,0,0,0,0,false,m.offset,m.capacity};
            if(!slot)return false;
        }
        if(!m.ready){
            int l=32767,t=32767,r=-32768,bottom=-32768;
            for(unsigned j=first;j<end;){
                int axis=bank.pieces[j].axis;
                Surface surface;
                bool lit=surface.setup(b,axis);
                do{
                    auto center=bank.pieces[j++].center;
                    if(!lit)continue;
                    int u=b.apply(0,center),v=b.apply(1,center);
                    int x0=(u-surface.rx)>>12,x1=(u+surface.rx+4095)>>12;
                    int y0=(v-surface.ry)>>12,y1=(v+surface.ry+4095)>>12;
                    if(x0<l)l=x0;
                    if(x1>r)r=x1;
                    if(y0<t)t=y0;
                    if(y1>bottom)bottom=y1;
                }while(j<end&&bank.pieces[j].axis==axis);
            }
            m.x=l;m.y=t;m.w=(r-l+1)&~1;m.h=bottom-t;m.ready=true;
            if(m.w<=0||m.h<=0||m.w>256||m.h>192)return false;
            unsigned bytes=4*m.w*m.h;
            if(m.capacity<bytes){
                if(!slot&&m.offset+m.capacity==allocated)allocated=m.offset;
                if(base+allocated+bytes>bank.limit){
                    // A change of shape can exhaust this view's spare
                    // space. Invalidate once and draw this frame directly.
                    clearParts();
                    return false;
                }
                m.offset=allocated;m.capacity=bytes;allocated+=bytes;
            }
            b.offset[0]-=l*4096;b.offset[1]-=t*4096;
            auto color=reinterpret_cast<Pixel*>(bank.area+base+m.offset);
            auto z=reinterpret_cast<int16_t*>(color+m.w*m.h);
            memset(z,0x80,bytes/2);
            memset(color,0,bytes/2);
            raster(b,first,end,color,z,m.w);
        }
        if(m.w<=0||m.h<=0||m.w>256||m.h>192)return false;
        auto color=reinterpret_cast<const Pixel*>(bank.area+base+m.offset);
        auto z=reinterpret_cast<const int16_t*>(color+m.w*m.h);
        int dx=m.x-left,dy=m.y-top;
        int x0=dx<0?-dx:0,x1=dx+m.w>256?256-dx:m.w;
        int y0=dy<0?-dy:0,y1=dy+m.h>192?192-dy:m.h;
        for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++){
            int src=j*m.w+i,dst=(j+dy)*256+i+dx;
            if(color[src]&&z[src]>=depth[dst]){
                pixels[dst]=color[src];depth[dst]=z[src];
            }
        }
        return true;
    }
    // Fast path for the exact resting pose. Never approximate Z by
    // shifting an exported 2x2 depth stamp from another camera.
    bool quarterView(const Game& g,unsigned obj,const ObjectPose& p,const Basis& b,
                     unsigned first,unsigned end){
        if(!bank.quarters||obj<Dynamic||p.angle.x||p.angle.z||p.localY||
           sceneScale!=1024||!bank.aligned())return false;
        unsigned id=obj-Dynamic;
        if(id>=g.room().bodyCount||g.room().bodies[id].actor!=RotatingGroup)return false;
        const auto& m=g.machines.poses[id];
        unsigned q=unsigned(m.quarter)&3;
        if(m.spin||!q||fabsf(p.angle.y-q*float(M_PI/2))>.00001f)return false;
        return reuse(b,first,end,1+id%24);
    }
    void over(const Tile& tile,int u,int v,int dz,int i0,int i1,int j0,int j1,unsigned used){
        for(int j=j0;j<j1;j++){
            if(!(used&(1u<<j)))continue;
            unsigned k=(j+v)*256+u+i0;
            auto src=tile.colors+32*j;
            auto z=tile.depth+16*(j>>1);
            for(int i=i0;i<i1;i++,k++){
                Pixel c=src[i];if(!c)continue;
                int d=dz+z[i>>1];
                if(d>=depth[k]){pixels[k]=c;depth[k]=d;}
            }
        }
    }

    static unsigned nonzero(float x){
        unsigned n;__builtin_memcpy(&n,&x,sizeof n);
        return n<<1;
    }
    static bool stationary(Vec3 v){
        return !(nonzero(v.x)|nonzero(v.y)|nonzero(v.z));
    }
    // Conservative projected bounds for rotating blocks. The sum
    // of absolute offsets bounds every rotation. A patch reaches
    // sqrt(8^2+8^2) pixels from its centre, plus rounding margin.
    void rotationLimits(const Game& g){
        auto& r=g.room();
        for(unsigned j=0,first=0;j<bank.groups&&j<64;j++){
            unsigned end=bank.groupEnds[j],obj=bank.pieces[first].object;
            auto& box=bank.extent[j];box.radius=0;
            if(obj>=Dynamic&&obj-Dynamic<r.bodyCount&&r.bodies[obj-Dynamic].actor==SpinBlock){
                auto p=r.bodies[obj-Dynamic].pivot;
                int x=px(p.x),y=px(p.y),z=px(p.z);
                box.x=across(p);box.y=-y;
                int span=0;
                for(unsigned i=first;i<end;i++){
                    auto a=bank.pieces[i].center;
                    int d=projection::magnitude(a[0]-x)+projection::magnitude(a[1]-y)+
                          projection::magnitude(a[2]-z);
                    if(d>span)span=d;
                }
                if(span<8192)box.radius=span+20;
            }
            first=end;
        }
        bank.extents=true;
    }
#ifdef FEZ_FULL
    __attribute__((noinline,optimize("Os")))
#endif
    void articulatedParts(const Game& g,float correction=0){
        unsigned n=bank.entry().mobileFaces;
        bool bounds=bank.groups>=6&&n&&sceneScale==1024&&bank.aligned();
        if(bounds&&!bank.extents)rotationLimits(g);
        for(unsigned j=0,group=0;j<n;++group){
            auto& first=bank.pieces[j];
            unsigned end=j+1;
            if(group<bank.groups)end=bank.groupEnds[group];
            else while(end<n&&bank.pieces[end].object==first.object)end++;
            if(first.object>=Dynamic&&first.object-Dynamic<g.room().bodyCount){
                auto& m=g.machines.poses[first.object-Dynamic];
                if(m.hidden||stationary(m.angle)){j=end;continue;}
                if(bounds&&group<64&&group<bank.groups&&stationary(m.displacement)){
                    auto b=bank.extent[group];
                    if(b.radius&&(b.x+b.radius<left||b.x-b.radius>=left+256||
                                  b.y+b.radius<top||b.y-b.radius>=top+192)){j=end;continue;}
                }
            }
            ObjectPose pose(g,first.object);
            if(pose.rotated()){
                // The handle turns with the camera. Round only their
                // common rotation, never the angle between the two.
                if(correction&&first.object==Dynamic+unsigned(g.machines.handle))
                    pose.angle.y+=correction;
                Basis b=pose.matrix();b.project(co,si,left,top);
#ifdef FEZ_DS_ISLANDS
                if(g.faraway.active()&&sceneScale!=1024){
                    // Apply the camera pullback to rotating mechanisms too.
                    // Their normal screen-space cache assumes unit scale.
                    for(int i=0;i<2;++i){
                        for(int k=0;k<3;++k)b.row[i][k]=scaleEdge(b.row[i][k],sceneScale);
                        int origin=(i?96:128)*Basis::One;
                        b.offset[i]=origin+int(((int64_t(b.offset[i])-origin)*sceneScale+512)>>10);
                    }
                    raster(b,j,end,pixels,depth);
                }else
#endif
                if(!quarterView(g,first.object,pose,b,j,end)&&(end-j<128||!reuse(b,j,end)))
                    raster(b,j,end,pixels,depth);
            }
            j=end;
        }
    }
    // The exporter emits object zero first, one non-overlapping 32x32
    // grid. Its opaque rows replace the cleared depth buffer outright.
    // Reuse the mask only while the matching decoded tile owns the slot.
    static unsigned solidRows(const Tile& tile,unsigned* used=nullptr){
        unsigned solid=0,any=0;
        // Two RGB555 pixels per word. A single AND certifies an
        // opaque row, and a single OR detects rows made solely of
        // holes. Mixed rows still use the exact per-pixel test.
        if(!(uintptr_t(tile.colors)&3)){
            auto src=reinterpret_cast<const turns::Word*>(tile.colors);
            for(unsigned bit=1;bit;bit<<=1,src+=16){
                unsigned either=0,all=~0u;
                for(int k=0;k<16;k+=4){
                    unsigned a=src[k],b=src[k+1],c=src[k+2],d=src[k+3];
                    either|=(a|b)|(c|d);all&=(a&b)&(c&d);
                }
                if(either)any|=bit;
                if((all&0x80008000)==0x80008000)solid|=bit;
            }
        }else for(unsigned y=0;y<32;y++){
            unsigned count=0;
            for(unsigned x=0;x<32;x++)count+=tile.colors[32*y+x]!=0;
            if(count)any|=1u<<y;
            if(count==32)solid|=1u<<y;
        }
        if(used)*used=any;
        return solid;
    }
    static inline void opaqueRow(Pixel* dst,int16_t* d,const Pixel* src,const int16_t* z){
#if defined(FEZ_FULL) && defined(__arm__)
        // The depth tile stores one sample per two horizontal pixels.
        // Expand each halfword in registers, without a scalar memcpy.
#define DOUBLE_PAIR(a,b) "mov " b "," a ",lsr #16\n orr " b "," b "," b ",lsl #16\n" \
                         "mov " a "," a ",lsl #16\n orr " a "," a "," a ",lsr #16\n"
#define EXPAND_FOUR "ldmia %[z]!,{r2,r4,r6,r8}\n" \
        DOUBLE_PAIR("r2","r3") DOUBLE_PAIR("r4","r5") \
        DOUBLE_PAIR("r6","r7") DOUBLE_PAIR("r8","r9") "stmia %[d]!,{r2-r9}\n"
        asm volatile(
            "ldmia %[i]!,{r2-r9}\n stmia %[o]!,{r2-r9}\n"
            "ldmia %[i]!,{r2-r9}\n stmia %[o]!,{r2-r9}\n"
            EXPAND_FOUR EXPAND_FOUR
            :[o]"+&r"(dst),[d]"+&r"(d),[i]"+&r"(src),[z]"+&r"(z)
            ::"r2","r3","r4","r5","r6","r7","r8","r9","memory");
#undef EXPAND_FOUR
#undef DOUBLE_PAIR
#else
        __builtin_memcpy(dst,src,64);
        for(int i=0;i<32;i++)d[i]=z[i>>1];
#endif
    }
    void landscape(const Tile& tile,unsigned mask,int u,int v,int j0,int j1,unsigned used=~0u){
        for(int j=j0;j<j1;j++){
            if(!(used&(1u<<j)))continue;
            auto src=tile.colors+32*j;
            auto z=tile.depth+16*(j>>1);
            auto k=(v+j)*256+u;
            auto dst=pixels+k;
            auto d=depth+k;
            if(!(mask&(1u<<j))){
                for(int i=0;i<32;i++)if(src[i]){
                    dst[i]=src[i];d[i]=z[i>>1];
                }
            }else if(u&1){
                // The two edges are unpaired. Repack the middle fifteen
                // words on the fly, keeping every store naturally aligned.
                auto c=reinterpret_cast<const unsigned*>(src);
                auto q=reinterpret_cast<unsigned*>(dst+1);
                auto b=reinterpret_cast<unsigned*>(d+1);
                dst[0]=src[0];dst[31]=src[31];d[0]=z[0];d[31]=z[15];
                unsigned prev=c[0],near=uint16_t(z[0]);
                for(int i=0;i<15;i++){
                    unsigned next=c[i+1],far=uint16_t(z[i+1]);
                    q[i]=(prev>>16)|(next<<16);
                    b[i]=near|(far<<16);
                    prev=next;near=far;
                }
            }else opaqueRow(dst,d,src,z);
        }
    }

    // The static prefix is sorted before every movable object in a
    // sheet. Reuse its candidate indices with a margin on each side of
    // the camera. Clipping is still exact and all dynamic objects retain
    // their original order. Zooms, new rooms and changed sides rebuild.
    struct TileWindow {
        int x=0,y=0;
        unsigned level=~0u,view=~0u,skip=0,count=0;
        uint16_t ids[128];
        void select(int left,int top,unsigned n,int scale){
            if(scale!=1024||n<80||n>65535){skip=count=0;view=~0u;return;}
            if(level==bank.level&&view==bank.orientation&&
               unsigned(left-x+24)<=48&&unsigned(top-y+24)<=48)return;
            x=left;y=top;level=bank.level;view=bank.orientation;
            count=skip=0;
            auto list=bank.tiles();
            for(unsigned k=0;k<n&&!list[k].object;k++){
                const auto& t=list[k];
                if(t.x<=x-56||t.x>=x+280||t.y<=y-56||t.y>=y+216)continue;
                if(count>=128){count=0;return;}
                ids[count++]=uint16_t(k);
            }
            unsigned end=count?unsigned(ids[count-1])+1:0;
            while(end<n&&!list[end].object)++end;
            skip=end-count;
        }
    } visibleTiles;

    // ELDERS has one static terrain layer. Only cache this layer,
    // with its exact signed depths. Light, stars and trails are drawn
    // every frame even at a fixed camera. The scratch area is shared
    // with the rotating-object cache (there are no moving meshes here).
    struct TempleLayer {
        Layer image;
        struct Span {uint16_t at,len;};
        Span spans[2048];
    };
    struct TempleView {
        int left,top,scale;
        unsigned view=~0u,count=0;
        bool ready=false;
    } temple;
    __attribute__((noinline)) bool replayTemple(const Game& g,unsigned a,int scale,TempleLayer*& build){
        if(g.location!=Elders||bank.entry().mobileFaces)return false;
        unsigned base=bank.poolEnd();
        if(base+sizeof(TempleLayer)>Reserve)return false;
        auto& m=temple;
        if(m.view!=a||m.left!=left||m.top!=top||m.scale!=scale){
            m={left,top,scale,a,0,false};
            return false;
        }
        auto ptr=reinterpret_cast<TempleLayer*>(bank.area+base);
        if(!m.ready){build=ptr;return false;}
        auto& data=ptr->image;
        for(unsigned j=0;j<m.count;j++){
            auto q=ptr->spans[j];
            unsigned i=q.at,n=q.len;
            if(i&1){pixels[i]=data.color[i];depth[i]=data.depth[i];++i;--n;}
            if(n){
                memcpy(pixels+i,data.color+i,2*n);
                memcpy(depth+i,data.depth+i,2*n);
            }
        }
        return true;
    }
    void captureTemple(TempleLayer& t){
        temple.count=0;
        for(unsigned i=0;i<256*192;){
            if(depth[i]==int16_t(0x8080)){++i;continue;}
            unsigned start=i;
            do ++i;while(i<256*192&&depth[i]!=int16_t(0x8080));
            if(temple.count==2048)return;
            t.spans[temple.count++]={uint16_t(start),uint16_t(i-start)};
        }
        memcpy(t.image.color,pixels,sizeof pixels);
        memcpy(t.image.depth,depth,sizeof depth);
        temple.ready=true;
    }
    // During the word spiral the camera pivots around a fixed
    // point. Keep all twelve orientations in RAM. The dot, beam,
    // sparkling dust, scrolling letters and sky still move freely.
    __attribute__((noinline)) bool wideTemple(const Game& g,unsigned a,int scale){
        if(!bank.wide.bytes||scale!=TempleViews::Scale)return false;
        auto& view=bank.wide.side[a];
        if(view.left!=left||view.top!=top)return false;
        float alpha=g.skyFade();
        if(alpha<=0)return false;
        if(alpha<1){
            float p=1-alpha;
            unsigned strength=projection::nearest(32*p*p*p);
            if(strength&&temple.ready&&temple.view==a&&!bank.stone&&bank.orientation==a&&
               temple.scale==scale&&temple.left==left&&temple.top==top){
                auto base=bank.poolEnd();
                auto& t=*reinterpret_cast<const TempleLayer*>(bank.area+base);
                for(unsigned j=0;j<temple.count;j++){
                    auto q=t.spans[j];
                    for(int i=q.at,end=i+q.len;i<end;i++)
                        pixels[i]=blend(pixels[i],t.image.color[i],strength);
                }
            }else if(strength)return false;
        }
        const auto* start=bank.wideData();
        unsigned off=view.begin;
        while(off<view.end){
            auto run=*reinterpret_cast<const TempleViews::Run*>(start+off);
            unsigned k=run.at,n=run.len,bytes=bufWidth4(n*2);
            off+=sizeof run;
            if(!n||k+n>256*192||off+bytes*2>view.end)fault(10);
            auto ink=reinterpret_cast<const Pixel*>(start+off);
            auto z=reinterpret_cast<const int16_t*>(start+off+bytes);
            if(!(k&1)){
                memcpy(pixels+k,ink,n*2);
                memcpy(depth+k,z,n*2);
            }else for(unsigned i=0;i<n;++i){pixels[k+i]=ink[i];depth[k+i]=z[i];}
            off+=bytes*2;
        }
        return true;
    }
    static unsigned bufWidth4(unsigned n){return (n+3)&~3u;}
    void prepareTerrain(unsigned a,bool clean=false){
        tiles.input[0]=0;
        bank.loadPieces();
        if(bank.orientation!=a||bank.stone!=clean){
            clearParts();
            temple.view=~0u;visibleTiles.view=~0u;plate.room=~0u;
        }
        bank.orient(a,clean);
    }
#include "pan_ds.inc"
    const Tile& terrainTile(unsigned a,unsigned n,const Stamp& t,unsigned& opaque,unsigned& used){
#if defined(FEZ_DSI) || defined(FEZ_TWL_TEST)
        if(!bank.stone&&bank.hasTurns&&bank.extra.enabled&&!bank.aligned()){
            if(auto hit=bank.warm.find(a,bank.sheet(a),n)){
                used=hit->used;opaque=hit->opaque;
                return hit->image;
            }
        }
#endif
        unsigned slot=bank.tileSlot(n);
        auto& tile=bank.slots?bank.pool[slot]:tiles.raw;
        if(!bank.slots||bank.ids[slot]!=n){
            if(!turns::tileDecode(bank.compressed(t,tiles.input,sceneScale==1024?left:WorldBank::NoClip,top),t.bytes,(uint8_t*)&tile,sizeof tile))fault(9);
            bank.ids[slot]=n;
            if(bank.slots)bank.opaqueRows[slot]=solidRows(tile,&bank.usedRows[slot]);
        }
        opaque=bank.slots?bank.opaqueRows[slot]:0;
        used=bank.slots?bank.usedRows[slot]:~0u;
        return tile;
    }
    void terrain(const Game& g,unsigned a,int scale=1024){
        if(g.location==Elders&&wideTemple(g,a,scale))return;
        prepareTerrain(a,g.location==Elders&&bank.wide.bytes&&g.skyFade()>=1);
        TempleLayer* capture=nullptr;
        if(g.location==Elders&&replayTemple(g,a,scale,capture))return;
        auto count=bank.stone?bank.wide.stone[a].count:bank.sheet(a).count;
        unsigned last=~0u;int dx=0,dy=0,dz=0;bool visible=false;
        const auto& r=g.room();
        auto& selection=visibleTiles;
        unsigned first=0;
        if(bank.limit<Reserve&&scale==1024&&!g.turning()
#ifdef FEZ_DS_ISLANDS
           &&!g.faraway.active()
#endif
        )
            first=pan(g,count);
        if(first){selection.skip=selection.count=0;selection.view=~0u;}
        else selection.select(left,top,count,scale);
        for(unsigned k=first;k<count-selection.skip;k++){
            unsigned n=k<selection.count?selection.ids[k]:k+selection.skip;
            auto& t=bank.tiles()[n];
            if(t.object!=last){
                last=t.object;
                dx=dy=dz=0;
                if(last>=Dynamic&&last-Dynamic<r.bodyCount){
                    unsigned id=last-Dynamic;
                    auto& m=g.machines.poses[id];auto kind=r.bodies[id].actor;
                    visible=!m.hidden&&!(nonzero(m.angle.x)|nonzero(m.angle.z))&&
                            !nonzero(m.angle.y)&&
                            (kind!=LightningPlatform||g.machines.lightning>0);
                    if(visible&&!stationary(m.displacement)){
                        dx=across(m.displacement);dy=-px(m.displacement.y);dz=z(m.displacement);
                    }
                }else if(!last)visible=true;
                else{
                    ObjectPose pose(g,last);
                    Vec3 offset=pose.displacement;
                    visible=pose.visible&&!pose.rotated();
                    if(visible&&!stationary(offset)){
                        dx=across(offset);dy=-px(offset.y);dz=z(offset);
                    }
                }
            }
            if(!visible)continue;
            int u=t.x+dx-left,v=t.y+dy-top;
            int x0=u,y0=v,x1=u+32,y1=v+32;
            if(scale!=1024){
                x0=128+(((u-128)*scale+512)>>10);x1=128+(((u-96)*scale+512)>>10);
                y0=96+(((v-96)*scale+512)>>10);y1=96+(((v-64)*scale+512)>>10);
            }
            if(x1<=0||y1<=0||x0>=256||y0>=192||x0>=x1||y0>=y1)continue;
            unsigned opaque,used;
            const auto& tile=terrainTile(a,n,t,opaque,used);
            if(scale!=1024){
                int sx=8192/(x1-x0),sy=8192/(y1-y0);
                int l=x0<0?0:x0,right=x1>256?256:x1;
                for(int j=y0<0?0:y0;j<y1&&j<192;j++){
                    int row=((j-y0)*sy+sy/2)>>8;
                    if(!(used&(1u<<row)))continue;
                    auto src=tile.colors+32*row;
                    auto z=tile.depth+16*(row>>1);
                    int off=(l-x0)*sx+sx/2,k=j*256+l,end=j*256+right;
                    // Stamp zero is a grid. Its cells never overlap,
                    // including after rounding their shared zoom edges.
                    if(!t.object){
                        for(;k<end;k++,off+=sx){
                            Pixel c=src[off>>8];
                            if(c){pixels[k]=c;depth[k]=z[off>>9];}
                        }
                    }else for(;k<end;k++,off+=sx){
                        Pixel c=src[off>>8];if(!c)continue;
                        int d=dz+z[off>>9];
                        if(d>=depth[k]){pixels[k]=c;depth[k]=d;}
                    }
                }
                continue;
            }
            int i0=u<0?-u:0,i1=u>224?256-u:32;
            int j0=v<0?-v:0,j1=v>160?192-v:32;
            if(!t.object&&bank.slots){
                if(!i0&&i1==32)landscape(tile,opaque,u,v,j0,j1,used);
                else for(int j=j0;j<j1;j++){
                    if(!(used&(1u<<j)))continue;
                    unsigned k=(v+j)*256+u+i0;
                    auto src=tile.colors+32*j;
                    auto z=tile.depth+(j>>1)*16;
                    for(int i=i0;i<i1;i++,k++)if(src[i]){
                        pixels[k]=src[i];depth[k]=z[i>>1];
                    }
                }
            }else over(tile,u,v,dz,i0,i1,j0,j1,used);
        }
        if(capture)captureTemple(*capture);
    }
    void waterfall(const Game& g,const Sprite& s){
        auto water=WaterfallView::at(g,s);
        if(!water.sheet||water.top<=water.bottom||fabsf(co)<.001f)return;
        // The camera is orthographic. All strips share the same horizontal
        // samples and per-column depth, including the two diagonal views.
        Pixel palette[4];water.palette(palette);
        gemFrame=~0u;
        for(int foam=0;foam<=(water.spray?1:0);foam++){
            int width=foam?128:96;
            float z0=water.z-(foam?1.f/16:1.f/32);
            float topY=foam?water.bottom+1.5f:water.top;
            Vec3 mid{water.x,topY,z0};
            int y0=sceneY(mid),y1=sceneY({mid.x,water.bottom,z0});
            int span=scaleEdge(foam?24:32,sceneScale);
            int w=scaleEdge(int(fabsf(co)*width+.5f),sceneScale);
            int x0=sceneX(mid)-w/2;
            if(w<=0||span<=0||y1<=0||y0>=192||x0>=256||x0+w<=0)continue;
            water.decode(foam?water.foam:water.stream,sprite,palette);
            int u0=x0<0?-x0:0,u1=x0+w>256?256-x0:w;
            // z changes over the apparent width of the turned plane.
            int step=int(65536.f*si*width/w*(co<0?-1:1));
            int depth0=int((si*mid.x+co*z0)*1048576)+32768-(w-1)*step/2;
            bool flip=foam?co<0:co>0;
            // The common straight view is a 1:1 copy. Walk along rows so
            // both color and depth remain hot in the small ARM9 cache.
            int start=y0<0?0:y0,stop=y1>192?192:y1;
            if(sceneScale==1024&&w==width&&fabsf(si)<.001f){
                int d=depth0>>16;
                if(flip)for(int j=0;j<span;j++){
                    Pixel* row=sprite+j*width;
                    for(int i=0;i<width/2;i++){
                        Pixel p=row[i];row[i]=row[width-1-i];row[width-1-i]=p;
                    }
                }
                // The level already has depth. Fill pairs only when both
                // samples of a row are opaque and clear the depth test.
                int v=(start-y0)%span;
                unsigned pair=unsigned(uint16_t(d))*0x10001u;
                // Wide copies are safe only for fully covered sides.
                // During the opening, the centre can show the doorway.
                bool full=!foam&&d<0&&u0==0&&u1==96;
                bool opaque=false;
                if(full)full=scanline::coverage(sprite,opaque);
                unsigned bias=unsigned(-d-1)*0x10001u;
                int edge=full?(x0&1):0;
                if(edge)scanline::shiftRight(sprite);
                for(int y=start;y<stop;y++){
                    auto* src=sprite+v*width+edge;
                    int first=y*256+x0;
                    // If x is odd, the aligned test includes the right
                    // neighbour (still on screen). It can only cause a
                    // conservative fallback. It is never overwritten.
                    if(full&&(!edge||depth[first]<=d)&&scanline::clearStrip(depth+first+edge,bias)){
                        if(edge){
                            pixels[first]=src[0];pixels[first+95]=src[95];
                            depth[first]=depth[first+95]=d;
                        }
                        int k=first+edge;
                        if(opaque)scanline::opaqueStrip(pixels+k,depth+k,src+edge,pair,96-edge*2);
                        else{
                            scanline::opaqueStrip(pixels+k,depth+k,src+edge,pair,32-edge*2);
                            scanline::opaqueStrip(pixels+k+64,depth+k+64,src+edge+64,pair,32-edge*2);
                            for(int i=32-edge;i<64+edge;i++)if(src[i]){
                                pixels[first+i]=src[i];depth[first+i]=d;
                            }
                        }
                    }else if(!(x0&1)){
                        for(int u=u0;u<u1;u+=2){
                            int k=first+u;
                            unsigned ink=*reinterpret_cast<const unsigned*>(src+u);
                            if(!ink)continue;
                            if((ink&0x80008000)==0x80008000&&depth[k]<=d&&depth[k+1]<=d){
                                *reinterpret_cast<unsigned*>(depth+k)=pair;
                                *reinterpret_cast<unsigned*>(pixels+k)=ink;
                            }else{
                                if(uint16_t(ink)&&depth[k]<=d){depth[k]=d;pixels[k]=ink;}
                                if((ink>>16)&&depth[k+1]<=d){depth[k+1]=d;pixels[k+1]=ink>>16;}
                            }
                        }
                    }else for(int u=u0;u<u1;u++){
                        int k=first+u;
                        if(src[u]&&depth[k]<=d){depth[k]=int16_t(d);pixels[k]=src[u];}
                    }
                    if(++v==span)v=0;
                }
                continue;
            }
            int colStep=(width<<16)/w;
            int firstCol=u0*colStep+colStep/2;
            if(flip){firstCol=(width<<16)-1-firstCol;colStep=-colStep;}
            int v=(start-y0)%span;
            for(int y=start;y<stop;y++){
                int row=sceneScale==1024?v:v*(foam?24:32)/span;
                auto* src=sprite+row*width;
                int first=y*256+x0;
                int col=firstCol,depthAt=depth0+step*u0;
                for(int u=u0;u<u1;u++,col+=colStep,depthAt+=step){
                    Pixel c=src[col>>16];
                    int k=first+u,d=depthAt>>16;
                    if(c&&d>=depth[k]){pixels[k]=c;depth[k]=int16_t(d);}
                }
                if(++v==span)v=0;
            }
        }
    }

    void stream(const Room& r,const Stream& p){
        // Clip the whole column, not its midpoint. Some streams are over
        // 40 blocks tall, so the centre can be several screens away.
        float face=p.rightX()*co-p.rightZ()*si;
        if(p.twoSided?fabsf(face)<.001f:face<.001f)return;
        int y0=96+scaleEdge(-px(p.top)-top-96,sceneScale);
        int y1=96+scaleEdge(-px(p.bottom)-top-96,sceneScale);
        if(y1<=0||y0>=192||y1<=y0)return;
        float x=p.x*co-p.z*si,half=p.width*fabsf(face)*.5f;
        int x0=128+scaleEdge(px(x-half)-left-128,sceneScale);
        int x1=128+scaleEdge(px(x+half)-left-128,sceneScale);
        if(x1<=0||x0>=256||x1<=x0)return;
        auto& f=r.frames[p.frame];
        int w=x1-x0,period=p.repeat?scaleEdge(f.h,sceneScale):y1-y0;
        if(period<1)return;
        int dx=x0<0?-x0:0,end=x1>256?256-x0:w;
        int start=y0<0?0:y0,stop=y1>192?192:y1;
        int mid=px(si*p.x+co*p.z),phase=(start-y0)%period;
        // An entire 1:1 column has a single depth in straight views.
        auto* src=p.data(r,sprite);
        if(src==sprite)gemFrame=~0u;
        if(period==f.h&&w==f.w&&face>.999f){
            for(int j=start;j<stop;j++){
                auto* row=src+phase*w;
                int first=j*256+x0;
                for(int i=dx;i<end;i++){
                    int k=first+i;
                    if(row[i]&&depth[k]<=mid){pixels[k]=row[i];depth[k]=mid;}
                }
                if(++phase==period)phase=0;
            }
            return;
        }
        // Reuse the horizontal samples and per-column depth during
        // turns. The final partial repeat ends exactly on the waterline.
        float slope=(p.rightX()*si+p.rightZ()*co)*p.width;
        for(int i=dx;i<end;i++){
            int tex=((2*i+1)*f.w)/(2*w);
            if(face<0)tex=f.w-1-tex;
            int d=px(si*p.x+co*p.z+slope*((i+.5f)/w-.5f)*(face<0?-1:1));
            int v=phase;
            for(int j=start;j<stop;j++){
                int k=j*256+x0+i;
                int row=period==f.h?v:v*f.h/period;
                Pixel ink=src[row*f.w+tex];
                if(ink&&depth[k]<=d){pixels[k]=ink;depth[k]=d;}
                if(++v==period)v=0;
            }
        }
    }


#include "planes_ds.inc"
#include "rain_ds.inc"
    void watcherEyes(const Game& g){
        using W=WatcherEyes;
        W::each(g,[&](Vec3,Vec3 p){
            const int center=across(p)-left;
            const int row=y(p)+(W::Drop-W::Radius)/16;
            const int d=z(p)+(W::Front+8)/16;
            int y0=96+scaleEdge(row-96,sceneScale);
            int y1=96+scaleEdge(row+1-96,sceneScale);
            for(int side=-1;side<=1;side+=2){
                int column=center+(side*W::Spread-W::Radius)/16;
                int x0=128+scaleEdge(column-128,sceneScale);
                int x1=128+scaleEdge(column+1-128,sceneScale);
                for(int v=y0;v<y1;++v)for(int u=x0;u<x1;++u){
                    if(unsigned(u)>=256||unsigned(v)>=192)continue;
                    unsigned i=v*256+u;
                    if(depth[i]<=d)pixels[i]=W::Color;
                }
            }
        });
    }
    Graphic bodyFrame(unsigned frame,unsigned width,unsigned height){
        Graphic f{};
        if(!bank.asset(bank.entry().assets+frame*sizeof f,&f,sizeof f)||
           f.w!=width||f.h!=height)fault(10);
        return f;
    }
    void geyser(Vec3 p,unsigned head,unsigned stream,float span){
        p.y-=1;
        int cx=sceneX(p),cy=sceneY(p);
        int half=scaleEdge(8,sceneScale);
        if(half<1||cx+half*3<0||cx-half*3>=256||cy-half>=192)return;
        int bottom=96+scaleEdge(-px(p.y-span)-top-96,sceneScale);
        if(bottom<0&&cy+half<0)return;
        if(cx+half>0&&cx-half<256&&bottom>0&&cy<192){
            // Clip only the visible rows. The last partial cel always
            // finishes on the waterline, independent of the platform lift.
            auto f=bodyFrame(stream,16,32);
            auto ink=art(f);
            int d=z(p),h=scaleEdge(f.h,sceneScale);
            int l=cx-half<0?0:cx-half,r=cx+half>256?256:cx+half;
            int first=cy<0?0:cy,last=bottom>192?192:bottom;
            int offset=(first-cy)%h;
            for(int j=first;j<last;j++){
                auto row=ink+(h==32?offset:offset*32/h)*16;
                for(int i=l;i<r;++i){
                    unsigned k=256*j+i;
                    int u=i-cx+half;if(half!=8)u=u*8/half;
                    if(depth[k]<=d&&row[u])pixels[k]=row[u];
                }
                if(++offset==h)offset=0;
            }
        }
        if(cy+half<=0)return;
        auto f=bodyFrame(head,48,16);
        auto ink=art(f);
        panelStrip(p,3,1,co,si,f,ink,32);
        panelStrip(p,3,1,-si,co,f,ink,32);
    }
    Flare glow;
    void warmGlow(const Game& g){
        if(!bank.explosion||sceneScale!=1024)return;
        auto& e=bank.entry();
        if(glow.stamp==e.local)return;
        auto id=g.room().clips[bank.explosion->walk].begin;
        glow.prepare(e.local,art(bodyFrame(id,64,64)));
    }
    void blast(Vec3 p,unsigned body,unsigned flare,unsigned rotation,float strength){
        blastAt(sceneX(p),sceneY(p),z(p)+8,body,flare,rotation,strength);
    }
    void blastAt(int cx,int cy,int d,unsigned body,unsigned flare,unsigned rotation,float strength){
        int side=scaleEdge(32,sceneScale),halo=scaleEdge(96,sceneScale);
        if(side<=0||halo<=0||cx+halo/2<=0||cx-halo/2>=256||cy+halo/2<=0||cy-halo/2>=192)return;
        unsigned alpha=unsigned(32*strength+.5f);
        for(int pass=0;pass<2;++pass){
            int span=pass?halo:side,w=pass?64:32;
            int l=cx-span/2,t=cy-span/2;
            if(l+span<=0||l>=256||t+span<=0||t>=192||(pass&&!alpha))continue;
            auto f=bodyFrame(pass?flare:body,w,w);
            auto ink=art(f);
            int x0=l<0?-l:0,x1=l+span>256?256-l:span;
            int y0=t<0?-t:0,y1=t+span>192?192-t:span;
            if(span==96&&pass&&alpha<=32&&glow.stamp==bank.entry().local&&glow.valid){
                glow.draw(pixels,depth,l,t,d,x0,x1,y0,y1,alpha);
                continue;
            }
            if(!pass&&span==32){
                // Rotate the indexing, never the source graphics.
                static constexpr int step[]={1,32,-1,-32};
                int du=step[rotation&3];
                for(int y=y0;y<y1;++y){
                    int u=x0,v=y;
                    BodyEffects::turn(rotation,31,u,v);
                    int i=v*32+u;
                    unsigned k=(t+y)*256+l+x0;
                    for(int x=x0;x<x1;++x,k++,i+=du)
                        if(ink[i]&&depth[k]<=d)pixels[k]=ink[i];
                }
                continue;
            }
            // Keep the 3:2 magnification of the flare. A backdrop must
            // never turn black where the original texture contains black.
            for(int y=y0;y<y1;++y){
                int v=span==w?y:span==96?(2*y+1)/3:(2*y+1)*w/(2*span);
                unsigned start=(t+y)*256+l;
                for(int x=x0;x<x1;++x){
                    unsigned k=start+x;
                    if(d<depth[k])continue;
                    int u=span==w?x:span==96?(2*x+1)/3:(2*x+1)*w/(2*span),row=v;
                    if(!pass)BodyEffects::turn(rotation,31,u,row);
                    Pixel c=ink[row*w+u];
                    if(!pass){if(c)pixels[k]=c;}
                    else if(c&32767)pixels[k]=BodyEffects::light(pixels[k],c,alpha);
                }
            }
        }
    }
    void bodyEffects(const Game& g){
        warmGlow(g);
        unsigned count=0,light=0;
        BodyEffects::each(g,[&](Vec3 p,unsigned head,unsigned stream,float span){
            geyser(p,head,stream,span);
        },[&](Vec3 p,unsigned body,unsigned flare,unsigned rotation,float strength){
            if(sceneScale!=1024||!glow.valid){
                blast(p,body,flare,rotation,strength);
                return;
            }
            if(unsigned(x(p)+47)>=351||unsigned(y(p)+47)>=287)return;
            light=flare;
            flashes[count++]={x(p),y(p),z(p)+8,uint16_t(body),uint8_t(rotation),uint8_t(32*strength+.5f)};
        });
        // A chain keeps every animated cel. Once three or more blasts
        // are on screen, share the halo of nearby bursts, weighted by
        // their remaining light. Distant flashes keep their own halo.
        Flare::Pool groups[8]{};
        unsigned n=0;
        for(unsigned j=0;j<count;++j){
            auto& m=flashes[j];
            bool pool=count>=3&&m.alpha;
            if(pool){
                unsigned i=0;
                for(;i<n;++i)if(groups[i].close(m))break;
                if(i==8)pool=false;
                else{
                    if(i==n)++n;
                    groups[i].push(m);
                }
            }
            blastAt(m.x,m.y,m.d,m.frame,light,m.turn,pool?0:m.alpha/32.f);
        }
        for(unsigned i=0;i<n;++i){
            auto& g=groups[i];
            int l=g.cx()-48,t=g.cy()-48;
            int x0=l<0?-l:0,x1=l+96>256?256-l:96;
            int y0=t<0?-t:0,y1=t+96>192?192-t:96;
            // Attenuate overlapping light so the core retains colour.
            unsigned alpha=g.amount>32?32+(g.amount-32)*3/10:g.amount;
            glow.draw(pixels,depth,l,t,g.d,x0,x1,y0,y1,alpha);
        }
    }
    void actors(const Game& g){
        auto& r=g.room();auto& e=bank.entry();
        for(unsigned j=0;j<r.info.sprites;j++){
            auto& s=r.sprites[j];
            if(s.type==Decoration){
                if(g.heart.phase==Game::Heart::Absent)continue;
                auto& a=r.planes[s.id>>24];
                if(a.actor()==79)waterfall(g,s);
                else if(Stream::tiled(r,s))
                    Stream::each(g,j,[&](const Stream& flow){stream(r,flow);});
                else panel(g,j,s,a);
                continue;
            }
            if(s.type!=Npc)continue;
            unsigned opacity=unsigned(bounded(g.npcOpacity(j))*32+.5f);
            if(!opacity)continue;
            auto p=g.pose(j);
            if(p.clip>=r.info.clips||!r.clips[p.clip].count)continue;
            int u=x(p.pos),v=y(p.pos);
            if(sceneScale>=1024&&(u< -128||u>384||v< -128||v>448))continue;
            Graphic f{};
            unsigned id=Residents::npcFrame(g,j,p.clip);
            if(id>=r.info.frames||!bank.asset(e.assets+id*sizeof f,&f,sizeof f)||!f.w)continue;
            int w=f.w,h=f.h;
            u-=w/2;v-=h;
            if(sceneScale!=1024){
                u=128+scaleEdge(u-128,sceneScale);
                v=96+scaleEdge(v-96,sceneScale);
            }
            if(u+scaleEdge(w,sceneScale)<=0||v+scaleEdge(h,sceneScale)<=0||u>=256||v>=192||w*h>16384)continue;
            auto src=art(f);
            int d=z(p.pos)+9;
            auto draw=[&](int x,int y,Pixel c){
                if(opacity>=32){point(x,y,d,c);return;}
                if(unsigned(x)>=256||unsigned(y)>=192)return;
                unsigned at=y*256+x;
                // Translucent NPCs affect colour only, leaving the
                // underlying depth and the player's silhouette intact.
                if(d>=depth[at])pixels[at]=blend(pixels[at],c,opacity);
            };
            for(int b=0;b<h;b++)for(int i=0;i<w;i++){
                Pixel c=src[b*w+i];if(!c)continue;
                int col=p.left?w-1-i:i;
                if(sceneScale==1024)draw(u+col,v+b,c);
                else for(int j=scaleEdge(b,sceneScale);j<scaleEdge(b+1,sceneScale);j++)
                    for(int k=scaleEdge(col,sceneScale);k<scaleEdge(col+1,sceneScale);k++)
                        draw(u+k,v+j,c);
            }
        }
    }
#ifdef FEZ_FULL
    __attribute__((noinline,noclone))
#endif
    void projectHero(const Game& g,Vec3 pos,int& u,int& d)const{
        if(!turningBolt(g)){u=x(pos);d=z(pos);return;}
        // Apply the camera rotation to the screw axis once. The rider
        // turns with the nut, so the grip offset in camera space is fixed.
        // Round it separately to avoid a one-pixel wobble at view changes.
        const auto& r=g.room();const auto& a=g.machines;
        auto center=r.bodies[a.handle].pivot;
        u=x(center)+px(r.across(a.riderStart)-r.across(center));
        d=z(center)+px(r.depth(a.riderStart)-r.depth(center));
    }
#ifdef FEZ_FULL
    __attribute__((noinline,noclone))
#endif
    void hero(const Game& g,int scale=1024,bool negative=false){
        auto& r=g.room();auto& p=g.player;auto a=p.animation(r);
        auto& cel=r.cel(a.clip,a.frame);auto f=cel.frame;
        if(celId!=cel.offset+1){
            if(f.w*f.h>sizeof bytes||!fetch(bank.catalog().fixedBytes+cel.offset,bytes,f.w*f.h))fault(11);
            celId=cel.offset+1;
        }
        int mid=int(p.spriteAnchor(r,f)+.5f);
        Vec3 pos=p.pos;
        if(g.turnDir && g.turnDir!=2 && g.dsTurnShift && fabsf((r.side&1)?co:si)>.01f)
            footing::projectTurn(pos,r.side,g.dsTurnShift);
        if(g.presenting())pos.y+=g.rewardLift;
        float dir=p.left?-1:1;
        if(p.clip==OverLadder)pos=r.point(r.across(p.hoistFrom)+dir*6/16,p.hoistTo.y-1.f/16,r.depth(pos));
        else if(p.clip==Lower)pos.y=p.hoistTo.y-10.f/16;
        else if(p.changingGrip()){
            float lip=r.across(pos)+(p.clip==LowerCorner?-dir:dir)*p.lipReach;
            float offset=p.clip==LowerCorner?-2.5f:p.clip==CornerToBack?-4.f:-2.f;
            pos=r.point(lip+dir*offset/16,p.hoistTo.y-9.f/16,r.depth(pos));
        }else if(p.clip==Corner||p.clip==PullCorner){
            float along=r.across(p.clip==PullCorner?p.hoistFrom:pos);
            float offset=p.lipReach+(p.clip==PullCorner?2.5f:-1.f)/16;
            pos=r.point(along+dir*offset,p.hoistTo.y-9.f/16,r.depth(pos));
        }else if(p.hanging>=0||p.pulling())pos.y=p.hoistTo.y-(p.clip==PullFront?8.f:9.f)/16;
        if(!g.turning())pos=footing::gripPlane(r,p,pos);
        if(g.location==Elders)pos=g.hero();
        int u,d;projectHero(g,pos,u,d);
        u-=p.left?f.w-mid:mid;
        int v=y(pos)-f.h;d+=10;
        // The half-turn through a tunnel interpolates the collision anchor
        // between two mouths. Only the near opening can show the sprite.
        // Clipping in screen space also covers the gap between separate towers.
        const bool crossing=g.enteringTunnel&&g.turning();
        int column=0,limit=f.w;
        if(crossing){
            Vec3 mouth=z(g.tunnelFrom)>=z(g.tunnelTo)?g.tunnelFrom:g.tunnelTo;
            int center=x(mouth)-u,half=px(fabsf((r.side&1)?si:co));
            if(p.left)center=f.w-center;
            if(center-half>column)column=center-half;
            if(center+half<limit)limit=center+half;
            if(column>=limit)return;
        }
        // The lip hides the part of the sprite already inside the pipe.
        int first=0,last=f.h;
        if(g.pipe.phase!=PipeRide::Off){
            float begin=0,end=1;
            if(!g.pipe.crop(pos.y,f.h/16.f,begin,end))return;
            first=int(begin*f.h+.5f);last=int(end*f.h+.5f);
        }
        const bool bare=r.bare(a.clip);
        // The donor modulates the occluded sprite by black at half alpha.
        // Apply it only where there is a nearer surface. Never tint the hat
        // through a wall or change the depth of the occluder.
        const bool shadow=g.phase==Playing&&g.act==Act::Free&&!g.enteringTunnel&&!g.warp.travelling&&
            !g.presenting()&&g.effect!=Reward::Chest&&g.effect!=Reward::OpeningDoor&&
            p.clip!=EnterDoor&&p.clip!=ExitDoor&&p.clip!=Victory;
        auto draw=[&](int k,int l,unsigned color){
            if(unsigned(k)>=256||unsigned(l)>=192)return;
            int at=l*256+k;
            if(d>=depth[at]||g.phase!=Playing)pixels[at]=color;
            else if(shadow)pixels[at]=0x8000|((pixels[at]&0x7bde)>>1);
            else if(!crossing&&!g.tour.visible&&!g.presenting()&&g.effect!=Reward::Chest&&!g.warp.travelling)pixels[at]=color;
        };
        for(int j=first;j<last;j++)for(int i=column;i<limit;i++){
            unsigned ink=gomez.palette[bytes[j*f.w+i]];
            if((ink&255)<128||(bare&&(ink>>24)>((ink>>16)&255)+40))continue;
            unsigned color=footing::layerInk(rgb8(ink>>8),g.dsShade)^(negative?0x7fff:0);
            int k=u+(p.left?f.w-i-1:i),l=v+j;
            if(scale!=1024){
                int end=128+scaleEdge(k-127,scale),bottom=96+scaleEdge(l-95,scale);
                k=128+scaleEdge(k-128,scale);l=96+scaleEdge(l-96,scale);
                for(int row=l;row<bottom;row++)for(int col=k;col<end;col++)
                    draw(col,row,color);
                continue;
            }
            draw(k,l,color);
        }
    }
    // The donor snaps the visual plane to room.water - .5 + tide, then
    // draws the two foam bands and the rays. The toxic contact height
    // used by movement is deliberately independent of the picture.
    void liquid(const Game& g){
        auto& r=g.room();auto kind=r.info.liquid;
        if(!kind||kind>Green||g.fade>=1||sceneScale<=0)return;
        auto& w=g.air.water;
        int line=-px(WaterInk::level(g))-top;
        int row=96+scaleEdge(line-96,sceneScale);
        if(row>=192+scaleEdge(26,sceneScale))return;
        auto palette=WaterInk::swatch[kind];
        WaterInk light(g,sky.data);
        int start=row<0?0:row;
        if(start<192)scanline::water(pixels+256*start,depth+256*start,
                                     light.lit(palette.body),light.lit(palette.deep),192-start);
        bool toxic=r.toxic();
        if(row>=-scaleEdge(32,sceneScale)){
            auto below=light.lit(palette.below),crest=light.lit(palette.crest);
            if(toxic){
                int last=row+scaleEdge(1,sceneScale);
                if(last<=row)last=row+1;
                if(last>192)last=192;
                if(last>start)scanline::fill(pixels+start*256,below*0x10001u,last-start);
                return;
            }
            int h=scaleEdge(2,sceneScale);if(h<1)h=1;
            int spacing=px(w.spacing);
            if(spacing<1)spacing=1;
            int extent=(128*1024+sceneScale-1)/sceneScale;
            int i=(left+128-extent)/spacing-1;
            for(;;++i){
                int x0=128+scaleEdge(i*spacing-left-128,sceneScale);
                if(x0>=256)break;
                int x1=128+scaleEdge((i+1)*spacing-left-128,sceneScale);
                if(x1<=0)continue;
                if(x0<0)x0=0;
                if(x1>256)x1=256;
                int crestY=row-scaleEdge(Weather::nearest(sinf(2*w.clock+i*1.76f)),sceneScale);
                for(int y=crestY-h;y<crestY+h;++y)if(unsigned(y)<192){
                    auto c=y<crestY?crest:below;
                    for(int x=x0;x<x1;++x)pixels[256*y+x]=c;
                }
            }
            float age=g.player.splashAge;
            if(age<.52f){
                auto noise=[](unsigned i){return (randomColor(i)&65535)/65535.f;};
                float strength=bounded(g.player.splashSpeed*.125f);
                for(int i=0;i<12;++i){
                    float height=age*((noise(i+19)*.7f+.3f)*(2+3.4f*strength)-10*age);
                    if(height<=0)continue;
                    float dx=(i&1?-1:1)*(.12f+age*(1+noise(i+3)*2));
                    int x=sceneX(g.player.splashPos)+scaleEdge(px(dx),sceneScale);
                    int y=row-scaleEdge(px(height),sceneScale);
                    if(unsigned(x)>=256)continue;
                    if(unsigned(y)<192)pixels[256*y+x]=crest;
                    if(i%3==0&&unsigned(y-1)<192)pixels[256*(y-1)+x]=crest;
                }
            }
        }
        if(toxic||row>=192||row< -scaleEdge(64,sceneScale))return;
        for(unsigned j=0;j<w.count;++j){
            auto& ray=w.shafts[j];
            int x=sceneX({ray.x,0,ray.z}),width=scaleEdge(px(ray.width),sceneScale);
            int length=scaleEdge(px(ray.length),sceneScale);
            if(length<1||width<1||x<=0||x-length-width>=256||row+length<=0)continue;
            float a=sinf(ray.age*.62831853f);
            int peak=Weather::nearest(51*a*(2-a)*256);
            int fall=peak/length;
            int y=row<0?-row:0;
            for(int q=peak-y*fall;y<length&&row+y<192&&q>0;++y,q-=fall){
                unsigned level=unsigned(q+1024)>>11;
                if(!level)break;
                Pixel add=level*0x421;
                int first=x-y-width,last=x-y;
                if(first<0)first=0;
                if(last>256)last=256;
                Pixel* base=pixels+256*(row+y);
                for(int u=first;u<last;++u)base[u]=addLight(base[u],add);
            }
        }
    }
#ifdef FEZ_FULL
    __attribute__((optimize("Os")))
#endif
    void rifts(const Game& g){
        if(!g.holes.enabled)return;
        auto art=RiftPage::get(bank.permanent,bank.catalog().fixedBytes);
        // The hazard is active before all three glitch channels have
        // appeared. Use its actual projection for both fill and outline.
        // Leave the controller's timers, sounds and capture logic alone.
        struct Box {int left,right,top,bottom,d;};
        Box boxes[sizeof g.holes.image/sizeof g.holes.image[0]];
        int l=256,r=0,a=192,b=0;
        unsigned n=0;
        auto& script=g.story;
        for(unsigned j=0;j<script.holeCount(g.location);++j){
            auto& box=script.holes[script.firstHole[g.location]+j];
            auto mid=box.center();
            int dx=px(box.high.x-box.low.x),dz=px(box.high.z-box.low.z);
            int w=scaleEdge(dx,Weather::nearest(fabsf(co)*sceneScale))+
                  scaleEdge(dz,Weather::nearest(fabsf(si)*sceneScale));
            int h=scaleEdge(px(box.high.y-box.low.y),sceneScale);
            int x=sceneX(mid)-w/2,y=sceneY(mid)-h/2;
            if(x>256||x+w<0||y>192||y+h<0||!w||!h)continue;
            int d=z(mid)+((Weather::nearest(fabsf(si)*dx+fabsf(co)*dz)+1)>>1);
            boxes[n++]={x,x+w,y,y+h,d};
            if(x<l)l=x;
            if(x+w>r)r=x+w;
            if(y<a)a=y;
            if(y+h>b)b=y+h;
        }
        if(l<0)l=0;
        if(r>256)r=256;
        if(a<0)a=0;
        if(b>192)b=192;
        if(l>=r||a>=b)return;
        // A one-pixel guard outside the LCD distinguishes a clipped
        // face from a real edge. Keep only the previous, current and
        // following rows of the visible union, after depth testing.
        uint8_t mask[3][260];
        auto prev=mask[0]+1,line=mask[1]+1,next=mask[2]+1;
        for(int y=a-1;y<=b;++y){
            memset(next+l-1,0,r-l+2);
            for(unsigned j=0;j<n;++j){
                auto& q=boxes[j];
                if(y<q.top||y>=q.bottom)continue;
                int x0=q.left<l?l:q.left,x1=q.right>r?r:q.right;
                if(q.left<l)next[l-1]=1;
                if(q.right>r)next[r]=1;
                if(unsigned(y)>=192){
                    memset(next+x0,1,x1-x0);
                }else for(int x=x0;x<x1;++x){
                    auto& z0=depth[256*y+x];
                    if(q.d>=z0){z0=q.d;next[x]=1;}
                }
            }
            if(y>a){
                auto dst=pixels+256*(y-1);
                for(int x=l;x<r;++x)if(line[x]){
                    dst[x]=!prev[x]?RiftPage::Blue:!next[x]?RiftPage::Red:
                           !line[x-1]?RiftPage::Blue:!line[x+1]?RiftPage::Red:Pixel(0x8000);
                }
            }
            auto old=prev;prev=line;line=next;next=old;
        }
        // Stars keep their original 64-pixel screen-space repeat.
        if(art)for(unsigned k=0;k<art->stars;k++){
            unsigned p=art->points[k];
            int x0=l+((int(p&63)-l)&63),y0=a+((int((p>>6)&63)+96-a)&63);
            for(int y=y0;y<b;y+=64)for(int x=x0;x<r;x+=64){
                unsigned at=y*256+x;
                if(pixels[at]!=0x8000)continue;
                for(unsigned j=0;j<n;++j){
                    auto& q=boxes[j];
                    if(q.d==depth[at]&&x>=q.left&&x<q.right&&y>=q.top&&y<q.bottom){
                        pixels[at]=art->palette[p>>12];break;
                    }
                }
            }
        }
    }
    void lights(const Game& g){
        auto& r=g.room();
        for(unsigned i=0;i<r.info.portals;i++){
            auto& door=r.doors[i];
            if(!door.gate()||g.unlocked(i)||g.gates[i].close<=0||z(Room::unproject(door.side,0,0,1))<=0)continue;
            auto shift=g.gateOffset(i);
            for(unsigned j=0;j<door.lock&&j<g.doorCubes();j++){
                if(g.gates[i].light(j,door.lock)<.1f)break;
                auto m=GateState::marker(j,door.lock);
                auto p=Room::unproject(door.side,door.center()+m.x,door.bottom+2+m.y,door.gateDepth()+m.z);
                p.x+=shift.x;p.y+=shift.y;p.z+=shift.z;
                int u=x(p),v=y(p),d=z(p)+1,n=door.lock==64?1:door.lock==32?2:3;
#ifdef FEZ_DS_ISLANDS
                if(g.faraway.active()){u=sceneX(p);v=sceneY(p);n=scaleEdge(n,sceneScale);}
#endif
                Pixel color=j<g.awardedGold()?rgb8(0xffda49):rgb8(0xe38bff);
                for(int l=-n;l<n;l++)for(int k=-n;k<n;k++)point(u+k,v+l,d,l==-n?0xffff:color);
            }
        }
    }
    void items(const Game& g){
        auto& r=g.room();
        for(unsigned i=0;i<r.info.items;i++){
            auto& it=r.items[i];
            if(!g.available(i)||it.kind==Chest)continue;
            auto pos=g.floatingItem(i);int u=x(pos),v=y(pos),d=z(pos)+8;
            int scale=1024;
#ifdef FEZ_DS_ISLANDS
            if(g.faraway.active()){scale=sceneScale;u=sceneX(pos);v=sceneY(pos);}
#endif
            if(u< -12||v< -12||u>=268||v>=204)continue;
            unsigned kind=it.actor();
            if(kind==SmallKey){
                for(int j=0;j<12;j++)for(int k=0;k<6;k++)
                    if((j<6&&(j==0||j==5||k==0||k==5))||(j>=6&&(k==2||((j&1)&&k>2))))
                        point(u+scaleEdge(k-3,scale),v+scaleEdge(j-6,scale),d,rgb8(0xffdf38));
            }else{
                unsigned n=scaleEdge(kind==GoldBit?4:8,scale);
                int width=1+int((n-1)*fabsf(cosf(g.clock*3.1f+i)));
                bool purple=kind==AntiCube;
                Pixel lit=purple?rgb8(0xd766ff):kind==HeartPiece?rgb8(0xff425b):rgb8(0xffdc24);
                Pixel shadow=purple?rgb8(0x621aa5):rgb8(0xed861c);
                for(int j=-n;j<int(n);j++)for(int k=-int(n);k<int(n);k++)
                    point(u+k,v+j,d,j==-int(n)||k==-int(n)?0xffff:k<width?lit:shadow);
            }
        }
        if(g.tour.visible){
            auto& d=g.tour;
            companion(g,g.dot(),d.spin,(d.yaw-g.drawAngle())*1.570796327f,d.scale);
        }else if(g.preview.visible())companion(g,g.preview.center,g.preview.time,0,g.preview.scale);
    }
#include "summon.inc"
    static Pixel blend(Pixel bg,Pixel fg,unsigned level){
        if(level>=32)return fg;
        unsigned rb=((bg&0x7c1f)*(32-level)+(fg&0x7c1f)*level)>>5;
        unsigned gr=((bg&0x03e0)*(32-level)+(fg&0x03e0)*level)>>5;
        return 0x8000|(rb&0x7c1f)|(gr&0x03e0);
    }
    void prop(const Game& g,unsigned clip,Vec3 at,unsigned opacity=32,bool front=false){
        auto& r=g.room();
        if(clip>=r.info.clips||!r.clips[clip].count)fault(10);
        unsigned id=r.clips[clip].begin;
        Graphic f{};
        if(!bank.asset(bank.entry().assets+id*sizeof f,&f,sizeof f)||!f.w||!f.h||
           f.w*f.h>16384||!bank.asset(f.offset,sprite,f.w*f.h*2))fault(10);
        gemFrame=~0u;
        if(g.location==Elders){
            stampScene(at,f.w,f.h,sceneScale,opacity);
            return;
        }
        int u=x(at)-f.w/2,v=y(at)-f.h/2,d=front?30000:z(at)+2;
        for(int j=0;j<f.h;j++)for(int i=0;i<f.w;i++){
            Pixel c=sprite[j*f.w+i];
            if(c&&unsigned(u+i)<256&&unsigned(v+j)<192)
                point(u+i,v+j,d,blend(pixels[(v+j)*256+u+i],c,opacity));
        }
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((target("thumb"),optimize("Os")))
#endif
    void stampScene(Vec3 center,int w,int h,int scale,unsigned opacity,int width=0){
        if(!width)width=scaleEdge(w,scale);
        int height=scaleEdge(h,scale);
        if(width<=0||height<=0)return;
        int l=sceneX(center)-width/2,t=sceneY(center)-height/2;
        int dx=w*65536/width,dy=h*65536/height;
        for(int j=t<0?0:t;j<t+height&&j<192;j++){
            auto row=sprite+(((j-t)*dy+dy/2)>>16)*w;
            for(int i=l<0?0:l;i<l+width&&i<256;i++){
                Pixel c=row[((i-l)*dx+dx/2)>>16];
                if(c){
                    auto& bg=pixels[j*256+i];
                    bg=blend(bg,c,opacity);
                }
            }
        }
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((target("thumb"),optimize("Os"),noinline))
#endif
    void ceremony(const Game& g,int angle){
        const auto& h=g.ritual;
        auto at=g.gem();
        if(g.act==Act::Warp)return;
        float alpha=g.hexOpacity();
        if(g.act>=Act::Beam&&(g.act<Act::Burst||(g.act==Act::Burst&&g.actTime<=.25f)))beam(g);
        if(h.sparkCount)ritualDust(g);
        if(g.act==Act::HatFall&&!g.glasses()){
            int k=projection::nearest(20*(1-g.hatStep())*HexSteps/(2*M_PI))-angle*int(HexSteps/Views);
            k%=int(HexSteps);if(k<0)k+=HexSteps;
            unsigned offset=bank.catalog().hexa+(2*HexSteps*HexSize*HexSize+k*HatSize*HatSize)*sizeof(Pixel);
            if(offset!=gemFrame){
                if(!fetch(bank.catalog().levels[Elders].local+offset,sprite,HatSize*HatSize*sizeof(Pixel)))fault(10);
                gemFrame=offset;
            }
            stampScene(g.hat(),HatSize,HatSize,sceneScale/4,32);
        }
        if(alpha>0){
            bool aligned=g.act==Act::Beam?g.actTime>2.75f:g.act>Act::Beam&&g.act<=Act::Disappear;
            float rotation=aligned?(g.act==Act::Matrix?h.orbit:0):h.rotation/float(2*M_PI);
            int k=int(roundf(rotation*HexSteps))-angle*int(HexSteps/Views);
            k%=int(HexSteps);if(k<0)k+=HexSteps;
            if(aligned)k+=HexSteps;
            unsigned offset=bank.catalog().hexa+unsigned(k)*HexSize*HexSize*sizeof(Pixel);
            if(offset!=gemFrame){
                unsigned base=bank.catalog().levels[Elders].local;
                if(!fetch(base+offset,sprite,HexSize*HexSize*sizeof(Pixel)))fault(10);
                gemFrame=offset;
            }
            stampScene(at,HexSize,HexSize,sceneScale,unsigned(alpha*32));
        }
        if(g.act==Act::Burst&&g.actTime>.25f){
            auto center=g.hat();
            int a=sceneX(center),b=sceneY(center)+1;
            for(unsigned i=0;i<h.rayCount;i++){
                auto& ray=h.rays[i];
                float l=ray.angle-ray.half,r=ray.angle+ray.half;
                float sy=sinf(l),ty=sinf(r);
                if(sy<.01f||ty<.01f)continue;
                int left=int(256*cosf(l)/sy),right=int(256*cosf(r)/ty);
                int reach=scaleEdge(px(ray.length*fminf(sy,ty)),sceneScale);
                int end=b-reach>0?b-reach:0;
                for(int j=b<192?b:191;j>=end;j--){
                    int x0=a-(((b-j)*left)>>8),x1=a-(((b-j)*right)>>8);
                    unsigned tint=unsigned(25*ray.opacity);
                    for(int k=x0<0?0:x0;k<=x1&&k<256;k++){
                        auto& bg=pixels[j*256+k];
                        bg=blend(bg,rgb8(0xe41560),tint);
                    }
                }
            }
        }
        if(g.act==Act::Shatter){
            for(unsigned n=0;n<128;n++){
                auto& s=h.shards[n];
                float d=h.faults.spread;
                Vec3 p{at.x+s.origin.x+d*s.direction.x,at.y+s.origin.y+d*s.direction.y,
                       at.z+s.origin.z+d*s.direction.z};
                int a=sceneX(p),b=sceneY(p),size=scaleEdge(n<64?6:3,sceneScale);
                for(int j=-size;j<size;j++)for(int i=-size;i<size;i++)
                    point(a+i,b+j,29000,i<0?rgb8(0xffcb53):j<0?0xffff:rgb8(0xdf7537));
            }
        }
        for(unsigned j=0;j<h.sparkCount;j++){
            auto& p=h.sparks[j];
            if(p.brightness()<.15f)continue;
            int a=sceneX(p.pos),b=sceneY(p.pos);
            for(int i=0;i<4;i++)point(a+(i&1),b+(i>>1),29000,i?rgb8(0xffdc61):0xffff);
        }
    }
#include "ending.inc"
    void codeDisplay(const Game& g){
        const auto& r=g.room();
        const auto& at=r.sprites[r.display].pos;
        for(unsigned side=0;side<4;side++){
            int normal=z(Room::unproject(side,0,0,1));
            if(normal<=0)continue;
            int width=(normal*3+8)/16;
            for(unsigned j=0;j<36;j++){
                unsigned light=unsigned(g.panel.lamps[j].light*(1-g.fade)*32);
                if(!light)continue;
                auto p=Room::unproject(side,.5f*(j%6)-1.25f,(35.f-8*(j/6))/16.f,1.51f);
                p.x+=at.x;p.y+=at.y;p.z+=at.z;
                int u=x(p),v=y(p),d=z(p)+3;
                for(int b=-3;b<=3;b++)for(int a=-width;a<=width;a++){
                    if(unsigned(u+a)>=256||unsigned(v+b)>=192)continue;
                    unsigned k=(v+b)*256+u+a;
                    bool rim=abs(a)==width||abs(b)==3;
                    point(u+a,v+b,d,blend(pixels[k],rim?rgb8(0x76eaff):0xffff,rim?light/2:light));
                }
            }
        }
    }
    void telescope(const Game& g){
        const auto& r=g.room();
        const auto& t=g.scope;
        unsigned opacity=unsigned(32*sinf(bounded(t.fade/.75f)*1.57079633f));
        if(!opacity)return;
        wash(0x8000,opacity/32.f);
        const int edge=160;
        auto layer=[&](unsigned clip,unsigned strength){
            if(!strength)return;
            Graphic f{};
            // Once the scene is complete its depth buffer can hold a
            // native 160x160 star chart, including the blinking signal.
            unsigned id=r.clips[clip].begin;
            if(!bank.asset(bank.entry().assets+id*sizeof f,&f,sizeof f)||
               f.w!=edge||f.h!=edge||!bank.asset(f.offset,depth,edge*edge*sizeof(Pixel)))fault(10);
            for(int j=0;j<edge;j++)for(int i=0;i<edge;i++){
                Pixel ink=depth[edge*j+i];
                if(!ink)continue;
                Pixel& dest=pixels[(j+16)*256+48+i];
                dest=blend(dest,ink,strength);
            }
        };
        unsigned night=unsigned(opacity*bounded(g.sun.night())+.5f);
        layer(r.sprites[r.eyepiece+2].idle,opacity-night);
        const auto& stars=r.sprites[r.eyepiece+(t.direction==3)];
        unsigned field=t.direction==3?unsigned(t.field()):t.direction;
        layer(field==0?stars.idle:field==1?stars.walk:stars.talk,night);
    }
    // Each face has an independent aperture. Use the depth of the frame
    // when a foreground trile overlaps the moving sky.
#if defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os")))
#endif
    void gate(const Game& g,Vec3 focus){
        const auto* sheet=GateSheet::at(bank.area,bank.entry().size);
        if(!sheet)return;
        auto p=g.room().gatePanel();
        int cx=x(p),cy=y(p);
        if(cx< -42||cx>298||cy< -31||cy>223)return;
        for(unsigned j=0;j<4;j++){
            auto dest=g.warpDestination(j);
            if(dest==LocationCount)continue;
            auto normal=Room::unproject(j,0,0,1);
            float face=normal.x*si+normal.z*co,skew=normal.x*co-normal.z*si;
            if(face<.0001f)continue;
            float mid=cx+25*skew;
            int l=int(ceilf(mid-31*face-.5f)),r=int(ceilf(mid+31*face-.5f));
            if(l<0)l=0;
            if(r>256)r=256;
            if(l>=r||r-l>64)continue;
            gemFrame=~0u;
            GateView pane{*sheet,sprite,face,skew,(l+.5f-cx)/16,r-l};
            pane.render(g,j,dest,co,si,focus);
            int base=z(p);
            for(int col=l;col<r;col++){
                int d=base+int(roundf(25*face-(col+.5f-mid)*skew/face));
                for(int row=0;row<62;row++){
                    int v=cy+row-31;
                    auto ink=sprite[row*64+col-l];
                    if(unsigned(v)<192&&ink&&depth[256*v+col]<=d)pixels[256*v+col]=ink;
                }
            }
        }
    }
#ifdef FEZ_DS_ISLANDS
#include "islands.inc"
#else
    void paint(const Game& g,Pixel* =nullptr){drawWorld(g);}
#endif
#if defined(FEZ_DSI) || defined(FEZ_TWL_TEST)
    template<class Read,class Stop>
    static bool prepareTurn(const Vec3& center,Read read,Stop stop){
        if(!bank.hasTurns||!bank.extra.enabled||!bank.aligned()||bank.stone)return false;
        if(!bank.warm.mem)return false;
        int cx=px(center.x),cy=px(center.y),cz=px(center.z);
        if(bank.warm.settled(bank.orientation,cx,cy,cz))return false;
        bool active=bank.warm.prepare(bank.orientation,bank.entry().local,
            [](unsigned a)->const Sheet&{return bank.sheet(a);},read,
            [&](unsigned a,const Sheet& s){
                float angle=turns::pose(a)*.261799388f;
                int x=px(cosf(angle)*center.x-sinf(angle)*center.z)-128;
                return bank.warm.decode(a,s,x,-cy-96,solidRows,stop);
            });
        if(!active)bank.warm.settle(bank.orientation,cx,cy,cz);
        return active;
    }
#endif
    static bool turningBolt(const Game& g){
        const auto& a=g.machines;
        return a.handle>=0&&a.turn&&g.room().bodies[a.handle].actor==Bolt;
    }
    static bool fineTurn(const Game& g){
        // The chest orbit uses lidStep rather than a player turn. Sample
        // the same intermediate sheets and protect them during catch-up.
        return bank.hasTurns&&bank.extra.enabled&&!g.ending.controls()&&
               (g.effect==Reward::Chest||g.turning()||turningBolt(g));
    }
    static int cameraIndex(const Game& g){
        bool fine=fineTurn(g);
        int pose=int(roundf(g.drawAngle()*(fine?6:3)));
        if(fine)pose=(pose%(2*int(Views))+2*int(Views))%(2*int(Views));
        else return (pose%int(Views)+int(Views))%int(Views);
        return turns::camera(pose);
    }
    // The terrain is sampled every 15 or 30 degrees. Pin that view to
    // the screw axis while the camera follows the player continuously.
    // Keep the live simulation and the collision planes untouched.
    float screwCamera(const Game& g,Vec3 focus,float sampled){
        if(!turningBolt(g))return 0;
        auto pivot=g.room().bodies[g.machines.handle].pivot;
        float angle=g.drawAngle()*1.570796327f;
        left=across(pivot)-128+px(cosf(angle)*(focus.x-pivot.x)-sinf(angle)*(focus.z-pivot.z));
        return sampled-angle;
    }
    void drawWorld(const Game& g,bool covered=false){
        int a=cameraIndex(g);
        float radians=unsigned(a)<Views?a*.5235987756f:(a-int(Views)+.5f)*.5235987756f;
        co=cosf(radians);si=sinf(radians);
        auto focus=g.camera;
        // Preserve the vertical field of the 240-line camera on 192 lines.
        bool ritual=g.location==Elders||g.act==Act::Warp;
        sceneScale=ritual?projection::nearest(g.pixelsPerUnit()*(1024.f/20)):1024;
#ifdef FEZ_DS_ISLANDS
        if(g.faraway.active()){
            sceneScale=projection::nearest(g.faraway.zoom()*(1024.f/3));
            if(g.phase==Leaving){
                auto* target=bank.islands?bank.islands->forSide(g.room().doors[g.portal].side):nullptr;
                if(!target)fault(17);
                focus=target->focus(g);
            }
        }else
#endif
        // A deliberate look can cross the automatic follow margin. Keep
        // the same camera as the sky through the gesture and its return.
        if(!g.looking&&!ritual&&!g.ending.controls()&&!g.filmCamera()&&!g.tour.visible&&!g.turning()){
            auto p=g.player.pos;
            if(fabsf(focus.y-p.y)>4.f||fabsf(float(across(focus)-across(p)))>96){
                focus=p;focus.y+=1.65f;
            }
        }
        if(g.location==AreaCodeMachine)focus.y+=bounded(.5f*(g.player.pos.y-38));
        left=across(focus)-128;top=-px(focus.y)-96;
        float correction=screwCamera(g,focus,radians);
#ifdef FEZ_DS_ISLANDS
        if(covered){
            // The outgoing picture is still fully opaque. Keep the
            // camera and destination cache current, skip hidden pixels.
            if(!g.faraway.landscape())prepareTerrain(a);
            return;
        }
#else
        (void)covered;
#endif
        if(g.ending.rebuild()){reconstruct(g);return;}
        if(g.ending.stage==Finale::LastVillage){
            if(g.ending.full||g.ending.film==Finale::Wait){finalFilm(g,a);return;}
            if(g.ending.film==Finale::Pixelizer||g.ending.film>=Finale::DrumZoom){
                closeUp(g,a);return;
            }
        }
        if(g.location==Elders&&g.skyFade()>=1)
            scanline::fill(depth,0x80808080u,192);
        else background(g);
#ifdef FEZ_DS_ISLANDS
        islands(g,focus);
        if(g.faraway.landscape())return;
#endif
        if(g.location==Elders)templeSky(g);
        terrain(g,a,sceneScale);articulatedParts(g,correction);lights(g);
        if(g.location==AreaCodeMachine)codeDisplay(g);
        if(g.room().hubGate())gate(g,focus);
        actors(g);
        if(bank.watching)watcherEyes(g);
        if(bank.explosion||bank.geyser)bodyEffects(g);
        items(g);rifts(g);
        if(g.location==Village&&!g.mailRead)prop(g,LetterTube,g.capsule());
        if(g.location==Elders)ceremony(g,a);
        if(g.act!=Act::Delivery&&!g.warp.hidden())hero(g,sceneScale);
        if(g.act==Act::Warp)summonHex(g);
        if(g.location==Elders&&g.glassesOpacity()>0){
            auto& s=g.room().sprites[g.history.global&WorldHistory::Finished64?13:12];
            prop(g,s.idle,g.hat(),unsigned(32*g.glassesOpacity()),true);
        }
        liquid(g);
        rainfall(g);
        gateBeams(g);
        if(g.effect==Reward::Chest)chestPrize(g);
        if(g.collector.flying||g.assembling||g.collector.opacity()>0)shards(g);
        if(!g.assembling&&(g.effect==Reward::Cube||g.effect==Reward::Anti||g.effect==Reward::Heart))prize(g);
        if(g.location==AreaTempleOfLove)heart(g);
        if(g.scope.visible())telescope(g);
        if(g.ending.stage==Finale::Capture||g.ending.stage==Finale::Rings||g.ending.white>0)
            burst(g.ending,x(g.ending.origin),y(g.ending.origin));
        if(g.location==Elders&&(g.act==Act::FirstTurn||g.act==Act::Shatter))faults(g);
#ifndef FEZ_FULL
        // On the LCD the master brightness unit applies these fades
        // after composition, in the same VBlank as the buffer flip.
        if(g.location==Elders||g.act==Act::Warp)wash(0xffff,g.flash());
#endif
    }
}; 
}
