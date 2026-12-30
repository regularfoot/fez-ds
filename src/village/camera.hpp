#pragma once
#include "travel.hpp"
#include "turn_walls.hpp"
#include "tile_bounds.hpp"
#include "../campaign/cover.hpp"

namespace village {
// Camera-space depth increases into the picture. The same basis drives
// polygon culling, the DS projection matrix, clouds and stars.
struct Lens {
    Axis side,tilt;
    int pos[3];
    glasses::Optics lens;
    static Axis rotate(const Pack& p,int phase){
        auto a=p.spin[(phase>>8)&255],b=p.spin[((phase>>8)+1)&255];
        auto mix=[&](int a,int b){return a+(((b-a)*(phase&255)+128)>>8);};
        return {mix(a.cosine,b.cosine),mix(a.sine,b.sine)};
    }
    Lens(const Pack& p,const Look& view) : side(rotate(p,view.heading())),tilt(rotate(p,view.elevation())) {
        auto eye=view.head;
        // Rotating the head must not round the optical offset separately on
        // each world axis. That moved the eye by a trixel at a time.
        pos[0]=lens.rounded(eye.x*16);
        pos[1]=lens.rounded(eye.y*16);
        pos[2]=lens.rounded(eye.z*16);
        lens.target(pos,eye.x,eye.y,eye.z);
        lens.rotate(side.cosine,side.sine,tilt.cosine,tilt.sine);
    }
    void project(int x,int y,int z,int& u,int& v,int& depth) const {
        int f=-side.d(x,z);
        u=side.u(x,z);
        v=tilt.d(f,y);
        depth=tilt.u(f,y);
    }
    // Perspective with a 72 degree vertical field, 1/4 unit near plane
    // and 128 units far. 1/16 block is 16 in VTX_16's Q12 format.
    void matrix(int* m) const {
        lens.matrix(*this,m);
    }
};
struct Geometry {
    // The exporter proves that every height of the camera fits in this
    // shared buffer, including the complete 0.1 unit optical orbit.
    static constexpr unsigned Max=71*256, Budget=1450;
    struct Figure {
        int x,y,z;
        unsigned address;
        int w,h;
        bool fixed,flip,single;
    } figures[32];
    unsigned people;
    Square faces[Max];
#ifdef FEZ_LAUNCHER
    // Banks H and I form a contiguous 48 KiB LCDC region while C is the
    // sub-screen bitmap. Only halfword accesses are legal here.
    static inline volatile uint16_t* const link=reinterpret_cast<volatile uint16_t*>(0x06898000);
    static_assert(Max*2<=49152);
#else
    uint16_t link[Max];
#endif
    uint16_t bins[256];
    unsigned count,visible;
    CoverPose lid;
    Axis blades;
    int hubX,hubY;
    bool opened,compact,tiled;
    unsigned shields;
    glasses::TurnWalls blockers;
    // The byte map lives after the texture bounds in discarded mesh
    // storage. A crowded scene may only have room for the static pass.
    uint8_t* candidates(){
        return reinterpret_cast<uint8_t*>(faces+count)+2*Slots;
    }
    uint16_t lifts[5];
    int offsets[4];
    int altitude(unsigned i) const {
        if(i<lifts[4])for(int j=0;j<4;j++)
            if(i>=lifts[j]&&i<lifts[j+1])return offsets[j];
        return 0;
    }
    void load(const Travel& game,Stage& scratch) {
        auto& p=game.pack;
        auto& s=p.scenes[game.outside?0:game.visit+1];
        count=0;blockers.count=0;
        tiled=s.planar();
        shields=tiled&&game.outside&&s.bitmap.bytes>=OutdoorBytes?
            (s.bitmap.bytes-OutdoorBytes)/sizeof(Shield):0;
        if(shields>Shield::Max)return;
        compact=tiled&&(s.format&Scene::Compact);
        if(s.planar()){
            // Decode in the same borrowed arena as the atlas, before
            // that upload. The tall tower can have more faces on disk
            // than in memory. A horizontal tile three trixels or more
            // behind its plane cannot turn towards this stationary eye.
            if(s.squares.bytes>WorkSize||s.count>WorkSize/sizeof(Square)||
               s.squares.bytes!=s.count*sizeof(Square))return;
            p.load(s.squares,scratch);
            int y=glasses::Optics::rounded(game.look.head.y*16);
            for(unsigned i=0;i<s.count;++i){
                Square q;
                for(unsigned k=0;k<sizeof q;++k)
                    reinterpret_cast<uint8_t*>(&q)[k]=scratch.bytes[k*s.count+i];
                if(s.count>Max&&i>=s.lift[4]&&(q.material&3)==1){
                    int dy=q.plane-y;
                    if((dy>=3&&(q.material&Square::Positive))||
                       (dy<=-3&&(q.material&Square::Negative)))continue;
                }
                if(count>=Max){count=0;return;}
                faces[count++]=q;
            }
        }else{
            if(s.count>Max||s.squares.bytes!=s.count*sizeof(Square))return;
            packed::decode(p.get<uint8_t>(s.squares.src),s.squares.packed,
                           reinterpret_cast<uint8_t*>(faces),s.squares.bytes);
            count=s.count;
        }
        memset(lifts,0,sizeof lifts);
        if(game.tower()){
            memcpy(lifts,s.lift,sizeof lifts);
            for(int j=0;j<4;j++)offsets[j]=int(game.world.offsets[j+1]*16+.5f);
        }else if(game.outside){
            // Removing a door must also remove its horizontal faces.
            unsigned dst=s.panels[0];
            for(int j=0;j<Homes;j++)if(!(game.visited&(1u<<j)))
                for(unsigned i=s.panels[j];i<s.panels[j+1];i++)faces[dst++]=faces[i];
            for(unsigned i=s.panels[Homes];i<count;i++)
                if(!game.gateOpen||i<s.gate[0]||i>=s.gate[1])faces[dst++]=faces[i];
            count=dst;
        }
        opened=game.chests&(game.outside?1:2);
        lid.set(p.keys[game.outside?0:1]);
        hubX=int(p.hub.x*256);hubY=int(p.hub.y*256);
        animate(game);
    }
    // An occluder must have no transparent index in its final DS tile.
    // Read the atlas before Stage is reused for palettes and physics.
    bool narrow(const Square& q) const {
        return compact&&(q.uv&8191)>=Scene::WideCells;
    }
    unsigned offset(const Square& q) const {
        unsigned cell=q.uv&8191;
        return narrow(q)?(cell+Scene::WideCells)*16:cell*32;
    }
    bool solid(const Square& q,const Stage& stage) const {
        auto p=stage.bytes+offset(q);
        unsigned length=q.uv&Square::Full?256:64;
        if(narrow(q)){
            for(unsigned i=0;i<length/4;i++){
                unsigned c=p[i];
                if(((c|(c>>1))&85)!=85)return false;
            }
        }else{
            for(unsigned i=0;i<length/2;i++)if(!(p[i]&15)||p[i]<16)return false;
        }
        return true;
    }
    // A wall that ends flush with the ground can win a W comparison
    // on a shared edge. Cull it only if the entire footprint between
    // the eye and the wall (including any head turn) is a solid floor.
#if defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os")))
#endif
    void underground(const Lens& view,const Stage& stage){
        if(!tiled)return;
        const int* eye=view.pos;
        int x=eye[0]>>4,z=eye[2]>>4,plane=eye[1]-65;
        auto fixed=[&](unsigned i){
            return !(faces[i].uv&(Square::Cover|Square::Rotor))&&
                !(i>=lifts[0]&&i<lifts[4]);
        };
        auto floor=[&](unsigned i){
            auto& q=faces[i];
            return (q.material&(Square::Negative|3))==1&&fixed(i);
        };
        // At least the near plane plus the 0.1 unit optical offset.
        for(unsigned i=0;i<count;i++){
            auto& q=faces[i];
            if(q.a==z&&q.b==x&&q.plane>plane&&q.plane<=eye[1]-7&&
               floor(i)&&solid(q,stage))plane=q.plane;
        }
        if(plane==eye[1]-65)return;
        uint32_t rows[32]{};
        x-=16;z-=16;
        for(unsigned i=0;i<count;i++){
            auto& q=faces[i];
            if(q.plane==plane&&floor(i)&&unsigned(q.b-x)<32&&
               unsigned(q.a-z)<32&&solid(q,stage))rows[q.a-z]|=1u<<(q.b-x);
        }
        auto hidden=[&](unsigned i){
            int p[3];center(faces[i],p);
            int axis=faces[i].material&3;
            if((axis==1?p[1]+1:p[1]+8)>plane)return false;
            auto interval=[&](int k,int base,int& l,int& h){
                int r=axis==k?0:8;
                int a=p[k]-r,b=p[k]+r-1;
                l=((a<eye[k]-3?a:eye[k]-3)>>4)-base;
                h=((b>eye[k]+3?b:eye[k]+3)>>4)-base;
                return l>=0&&h<32;
            };
            int l,r,t,b;
            if(!interval(0,x,l,r)||!interval(2,z,t,b))return false;
            unsigned mask=(~0u<<l)&(~0u>>(31-r));
            for(int y=t;y<=b;y++)if((rows[y]&mask)!=mask)return false;
            return true;
        };
        unsigned n=0;
        uint16_t moved[5]{};
        for(unsigned i=0;;i++){
            for(unsigned k=0;k<5;k++)if(i==lifts[k])moved[k]=n;
            if(i==count)break;
            if(fixed(i)&&hidden(i))continue;
            if(n!=i)faces[n]=faces[i];
            ++n;
        }
        memcpy(lifts,moved,sizeof lifts);
        count=n;
    }
#if defined(FEZ_SYNC_PROBE) || defined(LAB_HOST)
    // Only the independent diagnostics application can request a prior
    // filter. The game instantiates one path and has no network settings.
    static inline unsigned trial=0;
#endif
    static bool trimRotor(){
#if defined(FEZ_SYNC_PROBE) || defined(LAB_HOST)
        return !trial;
#else
        return true;
#endif
    }
    void trim(const Lens& view,Stage& stage){
#if defined(FEZ_SYNC_PROBE) || defined(LAB_HOST)
        if(trial==710)return trimFor<710>(view,stage);
        if(trial==726)return trimFor<726>(view,stage);
#endif
        trimFor<0>(view,stage);
    }
    template<unsigned Revision>
#if defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os")))
#endif
    void trimFor(const Lens& view,Stage& stage){
        constexpr bool legacy=Revision==710;
        underground(view,stage);
        if(!tiled)return;
        glasses::CoverList<legacy?12:glasses::TurnWalls::Capacity,Revision==0> near;
        struct Cell {int center[3],axis,object;};
        using Map=campaign::DepthCover<5,Cell,legacy?10:6>;
        constexpr unsigned table=WorkSize-4096,begin=table-6*Map::Side*Map::Side;
        static_assert(OutdoorBytes+Shield::Max*sizeof(Shield)<=begin);
        Map cover{stage.bytes+begin,stage.at<uint16_t>(table)};
        cover.begin();
        for(unsigned j=0;j<shields;++j){
            auto& s=stage.at<Shield>(OutdoorBytes)[j];
            int d=s.depth&3,z=(s.depth>>2)-view.pos[d];
            if(unsigned(z+256)>512)continue;
            if((z>0?s.w:s.h)&128)continue;
            int x=s.x-view.pos[(d+1)%3],y=s.y-view.pos[(d+2)%3];
            near.include(d,z*16,x*16,(x+2*(s.w&127))*16,y*16,(y+2*(s.h&127))*16);
            cover.rectangle(d,z,x,x+2*(s.w&127),y,y+2*(s.h&127));
        }
        auto cell=[&](const Square& q){
            Cell f;
            center(q,f.center);
            f.axis=q.material&3;
            f.object=0;
            for(int j=0;j<3;j++)f.center[j]=(f.center[j]-view.pos[j])*16;
            return f;
        };
        auto moving=[&](unsigned i){
            return (faces[i].uv&(Square::Cover|Square::Rotor))||
                (i>=lifts[0]&&i<lifts[4]);
        };
        for(unsigned i=0;i<count;i++){
            if(moving(i))continue;
            auto& q=faces[i];
            auto f=cell(q);
            int z=f.center[f.axis];
            if(unsigned(z+4096)>8192)continue;
            // Faces far enough to cover any sample cannot change sign
            // over the source camera's 0.1 unit orbit.
            if(q.material&(z>0?Square::Positive:Square::Negative))continue;
            if(!solid(q,stage))continue;
            if(!legacy||!shields){
                int u=f.center[(f.axis+1)%3],v=f.center[(f.axis+2)%3];
                near.include(f.axis,z,u-128,u+128,v-128,v+128);
            }
            if(count>Budget)cover.include(f,65);
        }
        unsigned j=0;
        uint16_t moved[5]{};
        for(unsigned i=0;;i++){
            for(unsigned k=0;k<5;k++)if(i==lifts[k])moved[k]=j;
            if(i==count)break;
            if(!moving(i)){
                auto f=cell(faces[i]);
                int z=f.center[f.axis];
                if((z>=48&&(faces[i].material&Square::Positive))||
                   (z<=-48&&(faces[i].material&Square::Negative)))continue;
                if(near.hidden(f.center,f.axis))continue;
                if(count>Budget&&cover.hidden(f,nullptr))continue;
                if(z>=48||z<=-48)faces[i].material&=~(Square::Positive|Square::Negative);
            }
            if(j!=i)faces[j]=faces[i];
            ++j;
        }
        memcpy(lifts,moved,sizeof lifts);
        count=j;
        bounds(stage);
        if constexpr(!Revision)stripBounds(view,stage);
        else if(hasStrips())memset(candidates()+count,0,count);
        if(!legacy&&near.count&&count*(sizeof(Square)+1)+2*Slots<=sizeof faces){
            blockers.count=near.count;
            memcpy(blockers.fixed,near.walls,near.count*sizeof(near.walls[0]));
            auto ids=candidates();
            unsigned rotor=~0u;
            for(unsigned k=0;k<count;k++){
                auto f=cell(faces[k]);
                if(trimRotor()&&(faces[k].uv&Square::Rotor)){
                    // The hub chooses one promising wall. Every rotated
                    // square must still pass the full test at draw time.
                    if(rotor==~0u){
                        f.center[0]=hubX-view.pos[0]*16;
                        f.center[1]=hubY-view.pos[1]*16;
                        rotor=blockers.choose(f.center,3);
                    }
                    ids[k]=rotor;
                }else ids[k]=moving(k)?0:blockers.choose(f.center,f.axis);
            }
        }
    }
    // The scanline cache shares the discarded tail of the fixed mesh.
    // The largest possible atlas has 8192 starting cells. Older layouts
    // and a mesh without that much spare space keep their full quads.
    static constexpr unsigned Slots=8192;
    bool boundsReady()const{return tiled&&count<=Max-Slots*2/sizeof(Square);}
    void bounds(const Stage& stage){
        if(!boundsReady())return;
        auto map=reinterpret_cast<uint16_t*>(faces+count);
        memset(map,255,Slots*sizeof(uint16_t));
        for(unsigned j=0;j<count;++j){
            auto& q=faces[j];
            auto& m=map[q.uv&8191];
            if(m==65535)m=glasses::TileBounds::measure(stage.bytes+offset(q),
                (q.uv&Square::Full)?16:8,narrow(q));
        }
    }
    unsigned margins(const Square& q)const{
        if(!boundsReady()||(q.uv&Square::Cover)||(!trimRotor()&&(q.uv&Square::Rotor)))return 0;
        unsigned edges=reinterpret_cast<const uint16_t*>(faces+count)[q.uv&8191];
        return q.material&Square::Mirror?glasses::TileBounds::flipped(edges):edges;
    }
    // Only the nearest tiled walls are split into vertical strips. Keep
    // a one-byte crop for each strip in the discarded mesh tail. Missing
    // space or a moving object falls back to the full bounding rectangle.
    static constexpr unsigned Strips=96,SpanBytes=16*Strips;
    bool hasStrips()const{
        return tiled&&count*(sizeof(Square)+2)+2*Slots+SpanBytes<=sizeof faces;
    }
    const uint8_t* strip(const Square& q)const{
        if(!hasStrips())return nullptr;
        auto map=reinterpret_cast<const uint8_t*>(faces+count)+2*Slots+count;
        unsigned n=map[&q-faces];
        return n?reinterpret_cast<const uint8_t*>(faces+Max)-16*n:nullptr;
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((noinline,optimize("Os"),target("thumb")))
#endif
    void stripBounds(const Lens& view,const Stage& stage){
        if(!hasStrips())return;
        auto map=candidates()+count;
        memset(map,0,count);
        unsigned n=0;
        for(unsigned j=0;j<count&&n<Strips;j++){
            auto& q=faces[j];
            int p[3];center(q,p);p[1]+=altitude(j);
            unsigned spare=16;
            if(!columns(q,p,view,spare)||solid(q,stage))continue;
            auto dest=reinterpret_cast<uint8_t*>(faces+Max)-16*(n+1);
            glasses::TileBounds::strips(dest,stage.bytes+offset(q),(q.uv&Square::Full)?16:8,
                narrow(q),bool(q.material&Square::Mirror),(q.material&3)==2);
            map[j]=++n;
        }
    }
    void animate(const Travel& game){
        auto& p=game.pack;
        unsigned phase=(game.clock%p.rotationPeriod)*256/p.rotationPeriod;
        blades=p.spin[(p.rotationSign*phase)&255];
    }
    void transform(const Square& q,int* p) const {
        if(q.uv&Square::Rotor){
            int x=p[0]-hubX,y=p[1]-hubY;
            p[0]=hubX+blades.u(x,y);
            p[1]=hubY+blades.d(x,y);
        }else if(opened&&(q.uv&Square::Cover))lid.open(p);
    }
    static void center(const Square& q,int* p) {
        int a=q.a*16+8,b=q.b*16+8,c=q.plane;
        int d=q.material&3;
        if(!d){p[0]=c;p[1]=a;p[2]=b;}
        else if(d==1){p[0]=b;p[1]=c;p[2]=a;}
        else{p[0]=a;p[1]=b;p[2]=c;}
    }
    // The exported squares are spatially sorted. Bound each run in world
    // coordinates once per visit. Rotors move independently of the camera.
    struct Visibility {
        static constexpr unsigned Run=16;
        struct Bound { int16_t x,y,z,r; } bounds[(Max+Run-1)/Run];
        uint16_t moving[256];
        unsigned first,last,fixed;
        int yaw,pitch;
    };
    void prepare(Visibility& cache) const {
        cache.first=count;cache.last=0;cache.yaw=-1;
        for(unsigned i=0;i<count;i+=Visibility::Run){
            int lo[]={32767,32767,32767},hi[]={-32767,-32767,-32767};
            for(unsigned j=i;j<count&&j<i+Visibility::Run;j++){
                auto& q=faces[j];
                if(q.uv&Square::Rotor){
                    if(j<cache.first)cache.first=j;
                    cache.last=j+1;
                    continue;
                }
                int p[3];center(q,p);p[1]+=altitude(j);
                if(opened&&(q.uv&Square::Cover)){
                    for(int& v:p)v*=16;
                    lid.open(p);
                    for(int& v:p)v=(v+8)>>4;
                }
                for(int k=0;k<3;k++){
                    if(lo[k]>p[k])lo[k]=p[k];
                    if(hi[k]<p[k])hi[k]=p[k];
                }
            }
            int total=0,big=0;
            for(int k=0;k<3;k++){
                lo[k]=(lo[k]+hi[k])>>1;
                int extent=hi[k]-lo[k];
                total+=extent;
                if(extent>big)big=extent;
            }
            // max(a,b,c) + half the other two bounds any rotated
            // component. Leave room for both Q12 rounding steps.
            int r=total<0?0:((total+big+1)>>1)+4;
            cache.bounds[i/Visibility::Run]={int16_t(lo[0]),int16_t(lo[1]),int16_t(lo[2]),int16_t(r)};
        }
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((optimize("O3")))
#endif
    inline void range(const Lens& view,unsigned begin,unsigned end,uint16_t* heads,int rotating) {
        for(unsigned i=begin;i<end;i++){
            const auto& q=faces[i];
            if(rotating>=0&&int(q.uv>>15)!=rotating)continue;
            int a=q.a*16+8,b=q.b*16+8,c=q.plane;
            int u,v,d;
            unsigned axis=q.material&3;
            if(axis==2){u=a;v=b;d=c;}
            else if(axis==0){u=c;v=a;d=b;}
            else{u=b;v=c;d=a;}
            if(i<lifts[4])v+=altitude(i);
            if(q.material&(Square::Positive|Square::Negative)){
                int plane=axis==1?v:c;
                int delta=(view.pos[axis]-plane)*256+view.lens.back[axis];
                if((q.material&Square::Positive)?delta<=0:delta>=0)continue;
            }
            if(q.uv&(Square::Cover|Square::Rotor)){
                int p[3]={u*16,v*16,d*16};
                transform(q,p);
                u=(p[0]+8)>>4;v=(p[1]+8)>>4;d=(p[2]+8)>>4;
            }
            u-=view.pos[0];v-=view.pos[1];d-=view.pos[2];
            int f=-view.side.d(u,d);
            int z=view.tilt.u(f,v)+2;
            if(z< -9)continue;
            int x=view.side.u(u,d),width=z-(z>>5)+18;
            if(unsigned(x+width)>unsigned(2*width))continue;
            int y=view.tilt.d(f,v),height=z*47/64+17;
            if(unsigned(y+height)>unsigned(2*height))continue;
            if(blockers.count){
                unsigned id=candidates()[i];
                if(id&&((q.uv&Square::Rotor)?blockers.rotorHidden(id,u,v,d,axis):blockers.hidden(id,u,v,d,axis)))continue;
            }
            int k=z<=0?0:z>=1024?255:z>>2;
            link[i]=heads[k];heads[k]=i+1;++visible;
        }
    }
    void select(const Lens& view){
        blockers.aim(view.lens.back);
        visible=0;
        for(auto& id:bins)id=0;
        range(view,0,count,bins,-1);
    }
    void select(const Lens& view,const Look& look,Visibility& cache){
        // Eye and static surfaces are fixed until Glasses is released.
        if(cache.yaw!=look.heading()||cache.pitch!=look.elevation()){
            blockers.aim(view.lens.back);
            cache.yaw=look.heading();cache.pitch=look.elevation();
            visible=0;
            for(auto& id:bins)id=0;
            for(unsigned i=0;i<count;i+=Visibility::Run){
                auto& c=cache.bounds[i/Visibility::Run];
                int x,y,z;
                view.project(c.x-view.pos[0],c.y-view.pos[1],c.z-view.pos[2],x,y,z);
                z+=c.r+2;
                int a=z+(z>>5)+19+c.r,b=z*25/32+18+c.r;
                if(z< -9||x< -a||x>a||y< -b||y>b)continue;
                unsigned end=i+Visibility::Run;
                range(view,i,end<count?end:count,bins,0);
            }
            cache.fixed=visible;
        }
        visible=cache.fixed;
        for(auto& id:cache.moving)id=0;
        range(view,cache.first,cache.last,cache.moving,1);
    }
    unsigned remaining() const {return visible<Budget?Budget-visible:0;}
    // A very close wall can span the whole screen. In that case the
    // polygon unit can alternate between neighbouring texture columns.
    // Split only as many strips as fit after all other squares.
    static unsigned extraColumns(const Square& q,unsigned edges){
        int shift=(q.material&3)==2?0:8;
        unsigned cuts=edges>>shift;
        return ((q.uv&Square::Full)?15:7)-(cuts&15)-((cuts>>4)&15);
    }
    static bool columns(const Square& q,const int* p,const Lens& view,unsigned& spare,unsigned edges=0){
        if((q.material&3)==1||(q.uv&(Square::Cover|Square::Rotor)))return false;
        if(unsigned(p[0]-view.pos[0]+24)>48||unsigned(p[2]-view.pos[2]+24)>48||
           unsigned(p[1]-view.pos[1]+30)>60)return false;
        unsigned extra=extraColumns(q,edges);
        if(spare<extra)return false;
        spare-=extra;
        return true;
    }
    template<class Emit> unsigned draw(Emit emit,const Visibility* cache=nullptr) const {
        unsigned n=0;
        for(unsigned k=0;k<256;k++){
            unsigned fixed=bins[k],moving=cache?cache->moving[k]:0;
            while(fixed||moving){
                // Ties use descending export order, including moving blades.
                auto& id=fixed>moving?fixed:moving;
                emit(faces[id-1]);
                if(++n==Budget)return n;
                id=link[id-1];
            }
        }
        return n;
    }
};
static_assert(sizeof(Geometry)<=192*1024,"Geometry shares the background cache");
}
