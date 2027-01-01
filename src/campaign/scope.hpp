#pragma once
#include "viewer.hpp"
#include "atlas_pages.hpp"
#include "cover.hpp"
#include "floor_cover.hpp"
#include "sky_scope.hpp"
#include "../village/head_turn.hpp"
#include "../village/near_cover.hpp"
#include "../village/tile_bounds.hpp"
#include "scope_order.hpp"
#include "beam_cover.hpp"
#include "stream_scope.hpp"

// Keep one-time setup compact. The per-frame projection remains ARM.
#if defined(FEZ_FULL) && defined(__arm__) && !defined(__clang__)
#define FEZ_LENS_SETUP __attribute__((noinline,optimize("Os"),target("thumb")))
#else
#define FEZ_LENS_SETUP
#endif

namespace campaign {
// The perspective path in liquid.inc uses the actual tide level, even
// for lava. The higher damage line is a separate gameplay boundary.
struct LiquidSurface {
    int y=0;
    unsigned color=0,alpha=0;
    void prepare(const Game& g,const int* eye,const SkyAsset& sky){
        auto& room=g.room();
        unsigned kind=room.info.liquid;
        alpha=0;
        if(!kind||g.fade>=1)return;
        if(kind>Green)return;
        // The entire quad uses one quarter of the terrain vertex scale.
        y=Weather::nearest(WaterInk::level(g)*64)-eye[1]*4;
        if(y<-16384||y>16384)return;
        alpha=room.toxic()?27:22;
        color=WaterInk(g,sky).lit(WaterInk::swatch[kind].body)&32767;
    }
};
// The simulation is stationary while looking around. Borrow its compressed
// views and the two software frame buffers for the DS geometry engine.
struct Scope {
    static constexpr int Budget=1504;
    static_assert(FindEnd<16384);
    // A clipped quad can grow a fifth vertex. Before submitting the
    // last batch, compare the live vertex count to the allowance spent.
    // Reclaim optional subdivisions first, then the least visible faces.
    static constexpr unsigned Tail=64,ClipMargin=32;
    unsigned reservedMargin=0;
    static void protect(unsigned used,unsigned cap,unsigned& n,unsigned j,unsigned& extra){
        // cap includes only terrain. Keep the allocation for actors,
        // liquid and rift strokes and leave a margin for the final batch.
        unsigned available=4*cap>used+ClipMargin?(4*cap-used-ClipMargin)/4:0;
        if(available<n-j){n=j+available;extra=0;}
        else if(available<n-j+extra)extra=available-(n-j);
    }
    // Vertex coordinates use 1/256 block and matrices use Q12. Change
    // the origin by 128 blocks without reducing near-wall precision.
    static int bandTranslation(const int* matrix,int row,int band){
        return matrix[12+row]+band*8*matrix[4+row];
    }
    static bool outsidePitch(int x,int y,int z){
        // For the 72 degree lens and the limits of sightStep, even the
        // steepest screen ray is shallower than 4:1 above or 7:1 below.
        // Overestimate the horizontal radius and allow for the corners
        // of a tile, the projection margin and the radius of the eye.
        int a=x<0?-x:x,b=z<0?-z:z;
        int r=a>b?a+(b+1)/2:b+(a+1)/2;
        return y>4*r+2048||y< -7*r-2048;
    }
    int eye[3],yaw,pitch;
    int c,s,t,h;
    glasses::HeadTurn motion{};
    glasses::Optics lens{};
    int heading()const{return motion.heading(yaw);}
    int elevation()const{return motion.elevation(pitch);}
    bool steer(int keys,float x=0,float y=0){
        if(x||y)return motion.turn(yaw,pitch,x,y);
        return motion.turn(yaw,pitch,!!(keys&16)-!!(keys&32),!!(keys&64)-!!(keys&128));
    }
    static constexpr int Groups=ScopeOrder::Groups;
    uint16_t bins[64*Groups],*links,*indices;
    Face* list;
    unsigned count,atlas,cuts[Groups];
    const Pattern* patterns;
    PartialAtlas partial;
    bool cached()const{return patterns||partial.data;}
    // Keep texture addresses stable between camera angles. Borrow the idle
    // sprite decoder after load(), including its staging space for ROM reads.
    uint16_t *owner,*used,*pending;
    Pattern* stage;
    unsigned stamp=0,hand=0,resident=0,ceiling=Budget,minimum=Budget;
    Residents* limitActors=nullptr;
    // The geometry engine has room for 6144 vertices. A stream and
    // both adjacent exposed rift faces can appear in the same pan.
    unsigned terrainLimit(const Residents& actors,bool wet)const{
        unsigned effects=actors.quads()+unsigned(wet);
        if(water.sheet)water.strips([&](float,float,float,float,bool){++effects;});
        const auto& falls=streams();
        if(effects+falls.count+Budget<=1536)return Budget;
        unsigned peak=0;
        for(int x=-4096;x<=4096;x+=8192)for(int z=-4096;z<=4096;z+=8192){
            unsigned n=0;
            for(unsigned k=0;k<falls.count;k++)n+=falls.quads[k].faces(x,z);
            if(n>peak)peak=n;
        }
        unsigned spare=1536-effects-peak;
        return spare<Budget?spare:Budget;
    }
    static constexpr unsigned Slots=2048,Batch=48,WaterSlot=Slots-32;
    WaterfallView water{};
    LiquidSurface liquid{};
    static_assert(Budget+4*StreamSet::Max<=WaterSlot);
    // Geometry and texture metadata use the tail of the idle sprite
    // scratch space, after the last in-flight group of terrain textures.
    StreamSet& streams()const{return *reinterpret_cast<StreamSet*>(stage+Batch);}
    // Keep the accepted face indices in the unused sprite scratch
    // while filling the texture cache. Rendering then walks one linear
    // array, without traversing all the depth lists a second time.
    uint16_t* submitted()const{return reinterpret_cast<uint16_t*>(&streams()+1);}
    // VTX_16 coordinates for the half-edges of a rotated surface.
    using EdgeSet=int16_t[FindEnd][3][3];
    int16_t (*edges)[3][3];
    SkyScope& sky()const{
        static_assert(sizeof(SkyScope)<=SkyReserve);
        return *reinterpret_cast<SkyScope*>(indices+(count>DepthWords?LinkStart:PageStart)-sizeof(SkyScope)/2);
    }
    uint16_t& link(unsigned id)const{return id<DepthWords?links[id]:indices[LinkStart+id-DepthWords];}
#ifdef FEZ_FULL
    // Keep the one-time material and geometry loader compact. Restore
    // the normal optimisation level for every operation during a turn.
#pragma GCC push_options
#pragma GCC optimize ("Os")
#pragma GCC target ("thumb")
#endif
    // Only an exact viewpoint may hide geometry. Between two nearby
    // stops use their visible outlines to supplement the live projection.
    // The streamed pyramid also uses a single coarse ranking when far away.
    static unsigned capacity(const Listing& e){
        return twl::work()?twl::WorkBytes:Reserve-e.size;
    }
    bool atEntrance(const Listing& e,const Vec3& p,unsigned address,bool& distant){
        distant=false;
        if(!(reinterpret_cast<const Local*>(bank.area)->flags&Local::Sight))return false;
        auto& table=*reinterpret_cast<SightDirectory*>(skyFrame);
        if(!fetch(address,skyFrame,512)||table.count>SightDirectory::Capacity)return false;
        if(table.bytes()>512&&!fetch(address+512,skyFrame+256,table.bytes()-512))return false;
        const int x=table.key(p.x),y=table.key(p.y),z=table.key(p.z);
        unsigned nearest=0,best=~0u,next=0,second=~0u;
        for(unsigned j=0;j<table.count;++j){
            auto a=table.point(j);
            unsigned delta=ScopeOrder::abs(x-a[0])+ScopeOrder::abs(y-a[1])+ScopeOrder::abs(z-a[2]);
            if(delta<best){
                next=nearest;second=best;nearest=j;best=delta;
            }else if(delta<second){next=j;second=delta;}
            if(!best)break;
        }
        bool whole=e.faces*sizeof(Face)<=capacity(e);
        if(!table.count||(best>96&&whole))return false;
        unsigned bytes=table.stride(e.faces);
        if(bytes>32768)return false;
        auto raw=reinterpret_cast<uint8_t*>(skyFrame);
        auto read=[&](unsigned j,uint8_t* dst){
            unsigned size=table.packed(j);
            unsigned at=address+table.offset(j,bytes);
            if(!size)return fetch(at,dst,bytes);
            auto scratch=raw+32768;
            return size<bytes&&fetch(at,scratch,bufWidth(size))&&packed::decode(scratch,size,dst,bytes);
        };
        bool pair=best&&whole&&second<=128&&second-best<=96;
        if(pair&&!read(next,raw+65536))return false;
        if(!read(nearest,raw))return false;
        if(best&&whole){
            // Preserve a primary silhouette or its overlapping layer.
            // Neither sample is allowed to suppress a newly exposed tile.
            for(unsigned i=0;i<bytes;i++){
                unsigned a=raw[i],b=pair?raw[65536+i]:0x77;
                raw[i]=ScopeOrder::advice(a&15,b&15)|(ScopeOrder::advice(a>>4,b>>4)<<4);
            }
        }
        distant=best!=0;
        return !distant;
    }
    void load(const Game& g,Viewer& v){
        auto& r=g.room();auto& e=bank.entry();
        auto p=g.sightPoint();
        yaw=int(r.side*64);pitch=0;motion={};
        eye[0]=px(p.x);eye[1]=px(p.y);eye[2]=px(p.z);
        lens.target(eye,p.x,p.y,p.z);
        links=v.pixels;indices=reinterpret_cast<uint16_t*>(v.depth);
        static_assert(sizeof v.bytes>=MaskSlots*sizeof(uint32_t));
        margins=reinterpret_cast<uint32_t*>(v.bytes);
        static_assert(sizeof v.depth==2*DepthWords&&sizeof v.pixels==2*DepthWords);
        if(!lensFits(e.faces,e.patterns))fault(13);
        edges=reinterpret_cast<int16_t(*)[3][3]>(v.sprite+(sizeof v.sprite-sizeof(EdgeSet))/2);
        bank.orientation=~0u;bank.landscape=bank.assetEnd=e.size;
#ifdef FEZ_DS_ISLANDS
        // The 3D mesh is about to replace the decoded panorama.
        bank.islands=nullptr;bank.islandBytes=0;bank.ahead={};
#endif
        bank.pieces=nullptr;bank.materials=nullptr;
        auto work=twl::work();
        list=reinterpret_cast<Face*>(work?work:bank.area+e.size);count=0;
        unsigned start=e.local+e.mesh;
        atlas=start+e.faces*sizeof(Face);
        unsigned space=capacity(e);
        auto& local=*reinterpret_cast<const Local*>(bank.area);
        unsigned size=AtlasPages::raw(e);
        unsigned meshBytes=AtlasPages::length(e,local);
        bool packedAtlas=local.flags&Local::PackedAtlas;
        if(packedAtlas&&(size>space||!meshBytes||meshBytes>bufWidth(size)))fault(13);
        patterns=nullptr;partial={};mate=nullptr;
        // The visibility map and the panorama are both idle here.
        // Keep the packed ranks and their compacted copy disjoint.
        static_assert(32768+65536<=sizeof skyFrame);
        auto rank=reinterpret_cast<uint8_t*>(skyFrame);
        bool distant;
        auto order=atEntrance(e,p,start+meshBytes,distant)?rank+32768:nullptr;
        unsigned priorMask=order?15:distant?3:0;
        bool whole=e.faces*sizeof(Face)<=space;
        auto guide=distant&&whole?rank+32768:nullptr;
        if(whole){
            if(packedAtlas){
                static_assert(sizeof v.pixels>=AtlasPages::BufferBytes);
                auto dst=reinterpret_cast<Pattern*>(list+e.faces);
                if(e.mobilePatterns>=e.patterns||
                   !fetch(start,list,AtlasPages::prefix(e))||
                   !readAtlasPages(e,meshBytes,dst,reinterpret_cast<uint8_t*>(v.pixels),
                                   [](){ScopeOrder::service();}))fault(13);
                patterns=dst;
            }else{
                if(!fetch(start,list,size<=space?size:e.faces*sizeof(Face)))fault(13);
                if(size<=space)patterns=reinterpret_cast<Pattern*>(list+e.faces);
            }
        }
        // Only the pyramid cannot hold both the collision tables and the
        // full mesh. Read in strips, keep the part near the stationary eye.
        static_assert(6*Cover::Side*Cover::Side<=sizeof v.pixels);
        static_assert(2048*2<=sizeof v.depth);
        Cover cover{reinterpret_cast<uint8_t*>(v.pixels),indices};
        bool covered=false;
        glasses::NearCover near;
        auto strip=reinterpret_cast<Face*>(v.sprite);
        unsigned last=~0u;bool visible=false,aligned=false,moving=false;
        FloorCover floor{};
        bool ground=whole&&floor.begin(list,e.faces,eye);
        Basis model{};
        for(int k=0;k<3;++k)for(int j=0;j<3;++j)edges[0][k][j]=k==j?128:0;
        for(unsigned base=0;base<e.faces;base+=1024){
            ScopeOrder::service();
            unsigned n=e.faces-base;if(n>1024)n=1024;
            if(!whole&&!fetch(start+base*sizeof(Face),strip,n*sizeof(Face)))fault(13);
            for(unsigned k=0;k<n;k++){
                unsigned id=base+k;
                unsigned priority=priorMask?(rank[id>>1]>>((id&1)*4))&priorMask:3;
                Face f=whole?list[id]:strip[k];
                if((priority&SightDirectory::Hidden)&&!f.object)continue;
                if(ground&&floor.hidden(f))continue;
                if(f.object==ClosedCascade){
                    // Two states share a position. Only the texture changes.
                    if(f.texture+1u>=e.patterns)fault(13);
                    f.texture+=g.waterfall<0;f.object=0;
                }
                if(f.object!=last){
                    last=f.object;
                    ObjectPose pose(g,last);
                    visible=pose.visible;
                    if(visible){
                        if(last>=FindEnd)fault(13);
                        model=pose.matrix();
                        aligned=!pose.rotated();
                        moving=!aligned||model.offset[0]||model.offset[1]||model.offset[2];
                        for(int i=0;i<3;i++){
                            model.offset[i]-=eye[i]*4096;
                            for(int j=0;j<3;j++)
                                edges[last][i][j]=int16_t((model.row[i][j]+16)>>5);
                        }
                    }
                }
                if(!visible||((priority&SightDirectory::Hidden)&&!moving))continue;
                unsigned span=f.axis>>4;
                f.axis&=15;
                if(f.axis&12){
                    int k=f.plane(),side=f.axis&12;
                    int d=(eye[k]-f.center[k])*256-lens.residual[k];
                    // Keep both windings only where the orbit of the
                    // eye crosses the authored plane. Re-evaluate those
                    // few signs on each turn, just like Wall::faces.
                    if(d>=-lens.Rear&&d<=lens.Rear)f.axis=k|(side<<4);
                    else{
                        if((side&4)?d<0:d>0)continue;
                        f.axis=k;
                    }
                }
                int x,y,z;
                if(!moving){
                    x=(f.center[0]-eye[0])*16;
                    y=(f.center[1]-eye[1])*16;
                    z=(f.center[2]-eye[2])*16;
                }else{
                    x=(model.apply(0,f.center)+128)>>8;
                    y=(model.apply(1,f.center)+128)>>8;
                    z=(model.apply(2,f.center)+128)>>8;
                }
                if(unsigned(x+32512)>65024||unsigned(z+32512)>65024)continue;
                if((y>2048||y< -2048)&&outsidePitch(x,y,z))continue;
                int band=y>32512?1:y< -32512?-1:0;
                if(unsigned(y+65280)>130560)continue;
                if(!whole){
                    if(count>=space/sizeof(Face))continue;
                    if(unsigned(x)*x+unsigned(y)*y+unsigned(z)*z>8192*8192&&(priority&3)==3)continue;
                }
                f.center[0]=x;f.center[1]=y-band*32768;f.center[2]=z;
                if(aligned)f.object=0;
                f.object|=uint16_t(band*16384);
                // A streamed mesh can omit individual cells of a wall,
                // so only resident meshes participate in the depth map.
                if(span&&whole&&!f.facing()&&!band&&!f.object){
                    int d=f.plane(),u=f.center[(d+1)%3]-128,v=f.center[(d+2)%3]-128;
                    near.include(d,f.center[d],u,u+256*(span&63),v,v+256*(span>>6));
                    if(!order){
                        if(!covered){cover.begin();covered=true;}
                        cover.include(f,span);
                    }
                }
                if(order)order[count]=moving?ScopeOrder::Mobile:ScopeOrder::tier(priority);
                if(guide)guide[count]=moving?4:priority;
                list[count++]=f;
            }
        }
        covered=covered&&count>Budget;
        if(covered||near.count){
            unsigned kept=0;
            for(unsigned i=0;i<count;++i){
                if(!(i&1023))ScopeOrder::service();
                auto& f=list[i];
                if(!f.facing()&&!f.band()){
                    if(!f.object&&near.hidden(f.center,f.plane()))continue;
                    if(covered&&cover.hidden(f,edges))continue;
                }
                {
                    if(order)order[kept]=order[i];
                    if(guide)guide[kept]=guide[i];
                    list[kept++]=list[i];
                }
            }
            count=kept;
        }
        // The observatory's atlas fits once the invisible sides of the
        // mesh have been discarded. Leave the streamed pyramid independent.
        if(!patterns&&count*sizeof(Face)+e.patterns*sizeof(Pattern)<=space){
            if(!fetch(atlas,list+count,e.patterns*sizeof(Pattern)))fault(13);
            patterns=reinterpret_cast<Pattern*>(list+count);
        }else if(whole&&!patterns){
            static_assert(sizeof v.pixels>=PartialAtlas::Bytes);
            if(!partial.load(list,count,e.patterns,space,atlas,v.pixels,ScopeOrder::service))fault(13);
        }
        if(cached()){
            static_assert(sizeof(BeamCover)<=DepthWords*sizeof(*links));
            auto& box=*reinterpret_cast<BeamCover*>(links);
            count=box.filter(list,count,patterns,partial,order,guide);
        }
        for(auto& cut:cuts)cut=count;
        if(count>Budget&&count<=DepthWords){
            count=ScopeOrder{links,indices,list,patterns,count,reinterpret_cast<int*>(v.sprite),reinterpret_cast<uint8_t*>(skyFrame),partial,edges}.build(cuts,order,guide);
        }
        // Long shafts can overflow the atlas before repeated tiles
        // are joined. After compaction the spare area beside the mesh
        // may fit all remaining patterns. Retry once while the tile
        // scratch is still idle, before the first head movement.
        if(!cached()&&whole&&count>Budget&&
           !partial.load(list,count,e.patterns,space,atlas,v.pixels,ScopeOrder::service))fault(13);
        if(cached())count=reinterpret_cast<BeamCover*>(links)->trim(list,count,patterns,partial,cuts);
        indexPages();
        ScopeOrder::service();
        v.celId=0;v.gemFrame=~0u;
        owner=v.sprite;used=owner+Slots;pending=used+Slots;
        stage=reinterpret_cast<Pattern*>(pending+Budget);
        static_assert((2*Slots+2*Budget)*2+Batch*sizeof(Pattern)+sizeof(StreamSet)+sizeof(EdgeSet)<=sizeof v.sprite);
        memset(indices,255,e.patterns*2);
        memset(owner,255,Slots*2);
        memset(used,0,Slots*2);
        stamp=hand=resident=0;
        auto* stream=WaterfallView::find(r);
        water=stream?WaterfallView::at(g,*stream):WaterfallView{};
        streams().load(g,eye,water.sheet?WaterSlot:Slots);
        v.residents.count=0;
        v.residents.load(g,eye,v.pixels,reinterpret_cast<uint32_t*>(skyFrame),streams().first,Budget);
        bool wet=r.info.liquid!=0;
        ceiling=minimum=terrainLimit(v.residents,wet);
        // In sparse rooms the nominal terrain cap already leaves
        // part or all of the clipping margin free.
        unsigned worst=Budget+streams().count+v.residents.quads()+wet;
        if(water.sheet)water.strips([&](float,float,float,float,bool){++worst;});
        reservedMargin=worst>=1536?0:1536-worst;
        if(reservedMargin>ClipMargin/4)reservedMargin=ClipMargin/4;
        limitActors=minimum<Budget?&v.residents:nullptr;
    }
#ifdef FEZ_FULL
#pragma GCC pop_options
#endif
    void project(int x,int y,int z,int& u,int& v,int& depth)const{
        int d=-((x*s+z*c+2048)>>12);
        u=(x*c-z*s+2048)>>12;
        v=(d*h+y*t+2048)>>12;
        depth=(d*t-y*h+2048)>>12;
    }
    // The compressed view scratch is idle until the glasses come off.
    // Extra links for very large meshes and the visibility index for
    // smaller ones are mutually exclusive.
    struct Vertex {
        uint32_t xz;
        int16_t y,pad;
        static uint32_t pack(int x,int z){
            return uint16_t(x)|(uint32_t(z)<<16);
        }
        // Two signed halfword products from one vertex or page read.
        static int dotPair(uint32_t xz,uint32_t axis){
#ifdef __arm__
            int v;
            asm("smulbb %0,%1,%2\n"
                "smlatt %0,%1,%2,%0" : "=&r"(v) : "r"(xz), "r"(axis));
#else
            int v=int16_t(xz)*int16_t(axis)+int16_t(xz>>16)*int16_t(axis>>16);
#endif
            return v;
        }
        int along(uint32_t axis)const{
            return (dotPair(xz,axis)+2048)>>12;
        }
    };
    struct Page {
        uint32_t center,radius;
        int16_t y,ry;
        uint16_t pad,end;
    };
    // The largest material set shares scratch with these pages. Keep
    // the same fine partitions in small views, and allow groups of 32
    // only when the closer depth layers fill the buffer.
    static constexpr unsigned PageSize=32;
    static constexpr unsigned PageCount=(DepthWords-PageStart)*sizeof(uint16_t)/sizeof(Page);
    static_assert(PageCount>=(DepthWords+PageSize-1)/PageSize+Groups&&PageStart%2==0);
    static_assert(PageCount>=(16328+11)/12+Groups);
    static constexpr unsigned Block=8*12;
    static_assert(PageCount>=(16328+11)/12+(16328+Block-1)/Block+2*Groups);
    Page *pages=nullptr,*blocks=nullptr;
    void indexPages(){
        strips=nullptr;centers=nullptr;
        pages=blocks=nullptr;
        if(count<=Budget||count>DepthWords)return;
        auto out=pages=reinterpret_cast<Page*>(indices+PageStart);
        unsigned length=count<=16328?12:count<=16*(PageCount-Groups)?16:PageSize;
        partition(out,length);
        if(length==12){blocks=out;partition(out,Block);}
    }
    FEZ_LENS_SETUP void partition(Page*& out,unsigned length){
        unsigned begin=0;
        for(auto cut:cuts)while(begin<cut){
            int lo[]={4096,4096,4096},hi[]={-4096,-4096,-4096},pad=0;
            unsigned end=begin+length;
            if(end>cut)end=cut;
            for(;begin<end;begin++){
                auto& f=list[begin];
                for(int k=0;k<3;++k){
                    int p=(k==1?f.height():f.center[k])>>4;
                    if(p<lo[k])lo[k]=p;
                    if(p>hi[k])hi[k]=p;
                }
                int r=(f.tilesU()+f.tilesV()-2)*12;
                int hasSign=pad&32768;
                if(f.facing())hasSign=32768;
                if(r>(pad&32767))pad=r;
                pad|=hasSign;
            }
            int x=(hi[0]+lo[0])>>1,y=(hi[1]+lo[1])>>1,z=(hi[2]+lo[2])>>1;
            out->center=Vertex::pack(x,z);out->radius=Vertex::pack(hi[0]-x,hi[2]-z);
            out->y=y;out->ry=hi[1]-y;
            out->end=end;out->pad=pad;++out;
        }
    }
    // The lens scales vertical coordinates by 5638/4096. Round the
    // reciprocal outward (93/128) and retain the whole tile margin.
    // The coarse and individual tests must use the same boundary.
    static int verticalLimit(int d){return (d*93+127)>>7;}
    // Project the whole page box against the four side planes. Each
    // normal is a Q14 linear form for +/-u - 31*d/32 or +/-v - 93*d/128.
    // The depth bias of two units contributes 31744 and 23808 in Q14.
    // Coefficients fit signed halfwords. Independent rounding of each
    // coefficient costs at most 0.313 trixel over all position bands.
    // Two rounded Q12 projections and the outward ceiling still fit
    // inside four extra trixels for rejection and three for acceptance.
    struct Boundary {
        uint32_t dir,spread;
        int dy,origin,margin;
        void setup(int x,int y,int z,int bias,int pad){
            dir=Vertex::pack(x,z);
            spread=Vertex::pack(__builtin_abs(x),__builtin_abs(z));
            dy=y;origin=bias;margin=bias+pad*16384;
        }
    } frustum[4];
    FEZ_LENS_SETUP void setFrustum(){
        for(int i=0;i<2;++i){
            int dir=i?-1:1;
            frustum[2+i].setup(4*dir*c+((s*t*31+16384)>>15),(h*31+4)>>3,
                             -4*dir*s+((c*t*31+16384)>>15),31744,22);
            int64_t k=93*t-dir*128*h;
            frustum[i].setup((s*k+65536)>>17,4*dir*t+((h*93+16)>>5),
                               (c*k+65536)>>17,23808,21);
        }
    }
    // -1 outside, 0 crossing a boundary, 1 wholly inside. Keeping far
    // pages in the same pass avoids a second scan at an open shaft.
    __attribute__((noinline)) int classify(const Page& page)const{
        int pad=(page.pad&511)*16384;
        bool whole=!(page.pad&32768);
        for(int n=0;n<4;++n){
            auto& a=frustum[n];
            int m=Vertex::dotPair(page.center,a.dir)+a.dy*page.y;
            int w=Vertex::dotPair(page.radius,a.spread)+__builtin_abs(a.dy)*page.ry;
            if(m-w>pad+a.margin)return -1;
            if(m+w>a.origin)whole=false;
        }
        return whole;
    }
    // After the first swap VRAM owns the complete sky. While the
    // viewpoint is fixed, reuse that RAM for the exact coordinates and
    // clipping margins used by the projection. Texture and model numbers
    // are only needed later for the subset that actually gets drawn.
    // Before rendering, far faces can use the same high nibble
    // as the close wall strips. The two sets are disjoint.
    int depthBias(unsigned j)const{
        auto& f=list[j];
        if(f.axis<4096||(strips&&strips[j]!=1))return 0;
        return (int16_t(f.axis)>>12)*2;
    }
    // Bit 9 of pad marks a one-sided plane intersecting the small
    // orbit of the camera. It cannot participate in a merged rectangle.
    Vertex *centers=nullptr,*more=nullptr;
    unsigned split=0;
    Vertex& vertex(unsigned j)const{
        return j<split?centers[j]:more[j-split];
    }
    // Long shafts can outgrow the panorama. Keep whole visibility
    // passes together. A pass fits either in the idle panorama or in
    // free scene storage before or after the last texture allocation.
    // The compressed views can reclaim that space on resetView().
    FEZ_LENS_SETUP bool extraCenters(){
        auto first=reinterpret_cast<uint8_t*>(list+count);
        auto work=twl::work();
        auto limit=work?work+twl::WorkBytes:bank.area+Reserve;
        const uint8_t *begin=first,*end=first;
        if(patterns){
            begin=reinterpret_cast<const uint8_t*>(patterns);
            end=reinterpret_cast<const uint8_t*>(patterns+bank.entry().patterns);
        }else if(partial.data){
            begin=reinterpret_cast<const uint8_t*>(partial.offset);
            end=reinterpret_cast<const uint8_t*>(partial.data+partial.size);
        }
        if(begin<first||end>limit)return false;
        split=0;
        for(auto n:cuts)if(n*sizeof(Vertex)<=sizeof skyFrame)split=n;
        unsigned bytes=(count-split)*sizeof(Vertex);
        if(begin-first>=int(bytes))more=reinterpret_cast<Vertex*>(first);
        else if(limit-end>=int(bytes))more=reinterpret_cast<Vertex*>(limit-bytes);
        else return false;
        // The small-tier index fits in spare space after compacting
        // tall atlases. Rebuild only once, while the first frame shows.
        auto right=limit;
        if(reinterpret_cast<const uint8_t*>(more)>=end)right=reinterpret_cast<uint8_t*>(more);
        unsigned slots=count/12+count/Block+2*Groups;
        if(!blocks&&right-end>=int(slots*sizeof(Page))){
            auto cursor=pages=reinterpret_cast<Page*>(const_cast<uint8_t*>(end));
            partition(cursor,12);
            blocks=cursor;
            partition(cursor,Block);
        }
        if(!split){centers=more;more=nullptr;split=count;}
        return true;
    }
    FEZ_LENS_SETUP void prepareCenters(){
        centers=nullptr;
        if(!pages)return;
        static_assert(alignof(Vertex)<=4 && sizeof(Vertex)==8);
        centers=reinterpret_cast<Vertex*>(skyFrame);
        more=nullptr;split=count;
        if(count*sizeof(Vertex)>sizeof skyFrame&&!extraCenters()){
            centers=nullptr;return;
        }
        for(unsigned j=0;j<count;j++){
            if(!(j&2047))ScopeOrder::service();
            auto& f=list[j];
            int pad=f.facing()?512:(f.tilesU()+f.tilesV()-2)*12;
            pad+=depthBias(j)*1024;
            vertex(j)={Vertex::pack(f.center[0]>>4,f.center[2]>>4),
                        int16_t(f.height()>>4),int16_t(pad)};
        }
    }
    // A block is eight complete 12-face pages, except at the end of
    // a priority pass. Accept or reject it only with the same conservative
    // bounds used for one page. Straddling blocks still use their pages.
    int region(unsigned j,Page*& page,Page*& block,unsigned& limit,unsigned& end)const{
        if(j==limit){
            limit=block->end;
            int zone=classify(*block++);
            if(zone){
                end=limit;
                page+=(end-j+11)/12;
                return zone;
            }
        }
        end=page->end;
        return classify(*page++);
    }
    struct Planes;
    void selectCenters(const Planes& crop){
        unsigned j=0,accepted=0;
        auto page=pages;
        auto block=blocks;
        unsigned limit=block?0:~0u;
        int cp=t,sp=h;
        auto forward=Vertex::pack(s,c),right=Vertex::pack(c,-s);
        auto dst=links;
        for(int group=0;group<Groups;++group){
            auto heads=bins+group*64;
            unsigned start=j<split?0:split;
            auto src=start?more:centers;
            while(j<cuts[group]){
                unsigned end;
                int zone=region(j,page,block,limit,end);
                if(zone<0){j=end;continue;}
                if(zone){
                    accepted+=end-j;
                    for(;j<end;j++){
                        auto& p=src[j-start];
                        int q=-p.along(forward);
                        // Keep the two-unit depth bias of the partial block
                        // path, adding it before the Q12 rounding step.
                        int d=(q*cp-p.y*sp+2048+2*4096)>>12;
                        int n=(d>>4)+(p.pad>>10);if(unsigned(n)>63)n=n<0?0:63;
                        dst[j]=heads[n];heads[n]=j+1;
                    }
                    continue;
                }
                for(;j<end;j++){
                    auto& p=src[j-start];
                    int pad=p.pad&511;
                    if(p.pad&512){
                        auto& f=list[j];
                        int k=f.plane();
                        int d=lens.back[k]-(k==1?f.height():f.center[k])*16;
                        if((f.facing()&64)?d<=0:d>=0)continue;
                        pad=0;
                    }
                    int q=-p.along(forward);
                    int d=(q*cp-p.y*sp+10240)>>12;
                    if(d< -9-pad)continue;
                    // The narrower vertical field rejects more faces in tall rooms.
                    // Delay the horizontal dot product until they pass this test.
                    int v=(q*sp+p.y*cp+2048)>>12;
                    int ey=__builtin_abs(v)-verticalLimit(d);
                    if(ey>17+pad)continue;
                    int u=p.along(right);
                    int ex=__builtin_abs(u)-d+(d>>5);
                    if(ex>18+pad)continue;
                    if(d>=64&&(ex>3||ey>3)&&
                       !crop.possible(list[j],ex>3?u:0,ey>3?v:0))continue;
                    int n=(d>>4)+(p.pad>>10);if(unsigned(n)>63)n=n<0?0:63;
                    dst[j]=heads[n];heads[n]=j+1;++accepted;
                }
            }
            if(accepted>=Budget)break;
        }
    }
    struct Planes {
        int matrix[16],planes[4][4];
        // Each of the four side planes is constant for this head pose.
        void setup(){
            for(int i=0;i<4;i++)for(int k=0;k<4;k++){
                int w=matrix[k*4+3],a=matrix[k*4+(i>>1)];
                planes[i][k]=i&1?w+a:w-a;
            }
        }
#ifdef FEZ_FULL
        __attribute__((noinline,optimize("O2")))
#endif
        bool possible(const Face& f,int u,int v)const{
            // The caller preserves the whole near shell and passes zero
            // for axes already inside the guard band. Beyond 64 units a
            // coordinate outside that band is necessarily nonzero.
            if(f.model())return true;
            int k=f.plane(),a=k==2?0:k+1,b=3-k-a;
            int w=f.tilesU(),h=f.tilesV();
            int x=f.center[0],y=f.height(),z=f.center[2];
            // Test the plane W +/- X or W +/- Y against the full face,
            // including merged repetitions. Allow three translation
            // units and four Q12 ticks per coordinate for fixed-point
            // rounding between the direction and the hardware matrix.
            int safe=12288+4*(__builtin_abs(x)+__builtin_abs(y)+__builtin_abs(z)+128*(w+h));
            auto inside=[&](int side,bool negative) __attribute__((always_inline)) {
                auto axis=planes[2*side+negative];
                int center=axis[0]*x+axis[1]*y+axis[2]*z+axis[3]*4096;
                int radius=128*(__builtin_abs(axis[a])*w+__builtin_abs(axis[b])*h);
                return center+radius>=-safe;
            };
            return (!u||inside(0,u<0))&&(!v||inside(1,v<0));
        }
    };
    void select(bool exhaustive=false){
        constexpr float step=glasses::HeadTurn::step/256;
        float a=heading()*step,b=elevation()*step;
        c=lens.rounded(4096*cosf(a));s=lens.rounded(4096*sinf(a));
        t=lens.rounded(4096*cosf(b));h=lens.rounded(4096*sinf(b));
        lens.rotate(c,s,t,h);
        Planes crop;lens.matrix(*this,crop.matrix);crop.setup();
        // Release only vertices the resident pass will actually skip.
        // Leave the fixed allowance for liquid, streams and body effects.
        if(limitActors){
            unsigned capacity=minimum+limitActors->clip(crop.matrix,c,s);
            ceiling=capacity>Budget?Budget:capacity;
        }
        memset(bins,0,sizeof bins);
        if(pages&&!exhaustive)setFrustum();
        if(centers&&!exhaustive){selectCenters(crop);return;}
        unsigned j=0,accepted=0;
        auto page=exhaustive?nullptr:pages;
        auto block=blocks;
        unsigned limit=block?0:~0u;
        for(int group=0;group<Groups;++group){
            while(j<cuts[group]){
                unsigned end=cuts[group];
                if(page){
                    int zone=region(j,page,block,limit,end);
                    if(zone<0){j=end;continue;}
                    if(zone){
                        // No boundary or near-eye winding to test. Only
                        // the original rounded depth is needed for bins.
                        accepted+=end-j;
                        for(;j<end;j++){
                            auto p=list[j].center;
                            int q=-(((p[0]>>4)*s+(p[2]>>4)*c+2048)>>12);
                            int d=((q*t-(list[j].height()>>4)*h+2048)>>12)+2;
                            int bucket=(d>>4)+depthBias(j);
                            int n=group*64+(bucket<=0?0:bucket>63?63:bucket);
                            links[j]=bins[n];bins[n]=j+1;
                        }
                        continue;
                    }
                }
                for(;j<end;j++){
                    auto& p=list[j].center;
                    if(int side=list[j].facing()){
                        int k=list[j].plane(),d=lens.back[k]-(k==1?list[j].height():p[k])*16;
                        if((side&64)?d<=0:d>=0)continue;
                    }
                    int x,y,d;project(p[0]>>4,list[j].height()>>4,p[2]>>4,x,y,d);
                    d+=2;
                    int pad=(list[j].tilesU()+list[j].tilesV()-2)*12;
                    int ex=__builtin_abs(x)-d+(d>>5),ey=__builtin_abs(y)-verticalLimit(d);
                    if(d< -9-pad||ex>18+pad||ey>17+pad)continue;
                    if(d>=64&&(ex>3||ey>3)&&
                       !crop.possible(list[j],ex>3?x:0,ey>3?y:0))continue;
                    int bucket=(d>>4)+depthBias(j);
                    int n=group*64+(bucket<=0?0:bucket>63?63:bucket);
                    link(j)=bins[n];bins[n]=j+1;++accepted;
                }
            }
            // Only later priority groups can be skipped. Within each
            // group nearby faces must still win regardless of mesh order.
            if(!exhaustive&&accepted>=Budget)break;
        }
    }
    template<class Emit>unsigned ordered(Emit emit)const{
        unsigned n=0;
        for(auto id:bins)while(id){
            unsigned i=id-1;
            emit(list[i],i,n);if(++n==ceiling)return n;id=link(i);
        }
        return n;
    }
    template<class Emit>unsigned draw(Emit emit)const{
        return ordered([&](const Face& f,unsigned,unsigned){emit(f);});
    }
    // At arm's length the projected texel can be tens of LCD pixels
    // wide. The DS perspective divider otherwise moves its edge from
    // row to row, even on a perfectly vertical door frame. Draw the
    // nearest columns with constant horizontal UVs. Never take a slot
    // from another wall, resident, waterfall or liquid surface.
    // A bit marks the first column of a run of identical 16-pixel
    // columns. Read unmodified 4bpp indices, including transparency.
    // The X wall has transposed UVs and therefore compares rows.
    uint16_t *strips=nullptr,*ink=nullptr;
    static bool nearby(const Face& f,int width=1024){
        return !f.object&&f.plane()!=1&&f.tilesU()==1&&f.tilesV()==1&&
            unsigned(f.center[1]+768)<=1536&&unsigned(f.center[0]+width)<=unsigned(width*2)&&
            unsigned(f.center[2]+width)<=unsigned(width*2);
    }
    // On a thin horizontal cap the floor can show through along
    // the tip of a branch. Split along the larger camera offset and
    // keep the original ink. Limit this to at most half a tile (8
    // occupied columns) so ordinary floors use one quad as before.
    static bool nearCap(const Face& f){
        return !f.object&&f.plane()==1&&f.tilesU()==1&&f.tilesV()==1&&
            unsigned(f.center[1]+512)<=1024&&unsigned(f.center[0]+1024)<=2048&&
            unsigned(f.center[2]+1024)<=2048;
    }
    static bool splitU(const Face& f){
        return f.plane()==2||(f.plane()==1&&__builtin_abs(f.center[0])>=__builtin_abs(f.center[2]));
    }
    static bool fineCap(unsigned mask){
        unsigned n=0;
        for(;mask;mask&=mask-1)if(++n>8)return false;
        return n>0;
    }
    static unsigned boundaries(const Pattern& tex,bool alongX){
        // Atlas entries and the transfer buffer are word-aligned.
        auto row=reinterpret_cast<const uint32_t*>(tex.indices);
        unsigned mask=1;
        if(!alongX){
            for(int j=1;j<16;++j){
                if(row[2*j]!=row[2*j-2]||row[2*j+1]!=row[2*j-1])mask|=1u<<j;
            }
        }else{
            uint32_t left=0,right=0;
            for(int j=0;j<16;++j){
                auto a=row[2*j],b=row[2*j+1];
                left|=a^(a<<4);
                right|=b^((b<<4)|(a>>28));
            }
            for(int k=0;k<8;++k){
                if(left&15)mask|=1u<<k;
                if(right&15)mask|=256u<<k;
                left>>=4;right>>=4;
            }
        }
        return mask;
    }
    // A cut inherited from the next row can split one large blank
    // area many times. Keep all shared cuts, but spend vertices only
    // on runs that contain a nonzero palette index.
    static unsigned visibleColumns(const Pattern& tex,bool alongX){
        auto row=reinterpret_cast<const uint32_t*>(tex.indices);
        unsigned mask=0;
        if(!alongX){
            for(int j=0;j<16;++j)if(row[2*j]|row[2*j+1])mask|=1u<<j;
        }else{
            uint32_t left=0,right=0;
            for(int j=0;j<16;++j){
                left|=row[2*j];right|=row[2*j+1];
            }
            for(int j=0;j<8;++j){
                if(left&15)mask|=1u<<j;
                if(right&15)mask|=256u<<j;
                left>>=4;right>>=4;
            }
        }
        return mask;
    }
    // When a floor passes through a grille, a texel just under
    // the floor may win the depth test at the intersection. Divide
    // the wall on this row. Only omit the narrow band below the
    // seam if the solid floor covers its projection from every eye.
    struct Joint {
        static constexpr int Gap=1,Orbit=BeamCover::Orbit;
        uint16_t slabs[64];
        unsigned count=0;
        void note(const Face& f,unsigned id,const Pattern* tex){
            if(!tex||!nearCap(f)||f.facing()||f.center[1]>=-Orbit||count>=64)return;
            BeamCover::Panel pad;
            if(!pad.read(f,*tex)||pad.hi[0]-pad.lo[0]!=256||
               pad.hi[2]-pad.lo[2]!=256)return;
            // A corner ray inside the frustum has length < 1.58
            // times its depth, even at maximum pitch. Round up.
            int distance=0;
            for(int j=0;j<3;++j){
                int d=__builtin_abs(int(f.center[j]))-Orbit-(j==1?0:128);
                if(d>0)distance+=d*d;
            }
            if(distance>=112*112)slabs[count++]=id;
        }
        // Project both ends of a horizontal segment onto the cap.
        // Extremal eye positions bound all intermediate projections.
        static bool inside(int mid,int lo,int hi,int height){
            int a=mid-128,b=mid+128;
            return lo>=a&&hi<=b&&(lo-a)*height>=(a+Orbit)*Gap&&
                   (b-hi)*height>=(Orbit-b)*Gap;
        }
        static unsigned row(const Pattern& tex,bool z,int y){
            unsigned bits=0;
            for(int i=0;i<16;++i){
                unsigned k=z?y*16+i:i*16+y;
                if((tex.indices[k/2]>>((k&1)*4))&15)bits|=1u<<i;
            }
            return bits;
        }
        bool divides(const Face& f,const Face* all,const Pattern* tex)const{
            if(!tex||!nearby(f)||f.facing())return false;
            int d=f.plane(),k=2-d,y=f.center[1],height=-Orbit-y;
            if(height<=0)return false;
            unsigned mask=0;
            for(unsigned i=0;i<count;++i){
                auto& p=all[slabs[i]];
                if(p.center[1]!=y||!inside(p.center[d],f.center[d],f.center[d],height))continue;
                if(!mask){
                    mask=row(*tex,d==2,7);
                    if(!(mask&~row(*tex,d==2,8)))return false;
                }
                int lo=f.center[k]-128+16*__builtin_ctz(mask);
                int hi=f.center[k]+128-16*(__builtin_clz(mask)-16);
                if(inside(p.center[k],lo,hi,height))return true;
            }
            return false;
        }
    };
    // After uploads the stream decoder is idle until we leave glasses.
    // Key by the original material, so palette pairing and evictions do
    // not invalidate any bounds. A collision simply keeps a full tile.
    static constexpr unsigned MaskSlots=1024;
    uint32_t* margins=nullptr;
    FEZ_LENS_SETUP void prepareMargins(){
        if(!margins)return;
        memset(margins,0,MaskSlots*sizeof(*margins));
        if(!cached())return;
        for(unsigned j=0;j<count;++j){
            if(!(j&2047))ScopeOrder::service();
            auto& f=list[j];
            if(f.object||f.tilesU()!=1||f.tilesV()!=1||
               unsigned(f.center[0]+1792)>3584||unsigned(f.center[1]+1536)>3072||
               unsigned(f.center[2]+1792)>3584)continue;
            unsigned id=f.texture;
            auto& entry=margins[id&(MaskSlots-1)];
            if((entry>>16)==id+1)continue;
            if(auto t=partial.get(patterns,id)){
                unsigned edges=glasses::TileBounds::measure(t->indices,16,false);
                if(edges)entry=((id+1)<<16)|edges;
            }
        }
    }
    unsigned bounds(const Face& f)const{
        if(!margins||f.object||(f.axis&0xf3c))return 0;
        unsigned v=margins[f.texture&(MaskSlots-1)];
        return (v>>16)==unsigned(f.texture)+1?uint16_t(v):0;
    }
    FEZ_LENS_SETUP void prepareStrips(){
        prepareMargins();
        ink=strips=nullptr;
        if(!cached()||count>Samples)return;
        // Keep columns between the face links and the predicted materials.
        strips=links+count;
        if(!agenda)ink=strips+count;
        // A straight edge must have the same vertices on both rows of
        // a wall. Otherwise the DS can round an interior corner across
        // the adjacent long edge, exposing one pixel of sky. Share only
        // the cut positions. Each tile keeps its own UVs and palette.
        Joint joint;
        uint16_t heads[128]{};
        for(unsigned j=0;j<count;j++){
            if(!(j&2047))ScopeOrder::service();
            auto& f=list[j];
            strips[j]=1;
            if(nearCap(f)){
                auto tex=partial.get(patterns,f.texture);
                joint.note(f,j,tex);
                if(tex){
                    bool u=splitU(f);
                    unsigned visible=visibleColumns(*tex,u);
                    if(fineCap(visible)||fineCap(visibleColumns(*tex,!u))){
                        if(ink)ink[j]=visible;
                        strips[j]=boundaries(*tex,u);
                    }
                }
            }else if(nearby(f,ink?1280:1024)){
                auto tex=partial.get(patterns,f.texture);
                if(ink){
                    unsigned visible=tex?visibleColumns(*tex,f.plane()==2):65535;
                    if((visible&0x8001)&&!nearby(f))continue;
                    ink[j]=visible;
                }
                unsigned mask=tex?boundaries(*tex,f.plane()==2):65535;
                int x=f.center[0],z=f.center[2];
                unsigned key=unsigned(x>>4)*17u+unsigned(z>>4)*37u+f.plane();
                auto& head=heads[(key^(key>>7))&127];
                unsigned id=head;
                for(;id;id=links[id-1]){
                    auto& q=list[id-1];
                    if(q.center[0]==x&&q.center[2]==z&&q.plane()==f.plane()&&
                       !((q.center[1]-f.center[1])&255))break;
                }
                if(id){
                    strips[id-1]|=mask;
                    links[j]=id-1;strips[j]=0;
                }else{
                    links[j]=head;head=j+1;strips[j]=mask;
                }
            }
        }
        // The sort key is dead now. Cache the number of visible runs
        // in that nibble, so ordinary faces never touch the strip table
        // during a turn. Only an all-ones mask can have sixteen runs.
        for(unsigned j=0;j<count;j++){
            if(!strips[j])strips[j]=strips[links[j]]|1;
            if(strips[j]==1)continue;
            unsigned active=ink?(ink[j]&=strips[j]):strips[j];
            unsigned n=0;
            for(unsigned k=active;k;k&=k-1)++n;
            auto& f=list[j];
            f.axis=(f.axis&4095)|((n==16?15:n)<<12);
            // The first edge is implicit. Reserve its bit for the
            // extra horizontal cut only after sharing vertical edges.
            if(n&&joint.count&&f.plane()!=1&&joint.divides(f,list,partial.get(patterns,f.texture)))
                strips[j]&=~1u;
        }
    }
    unsigned columns(const Face& f,unsigned& free,const int* m)const{
        return columnsAt(&f-list,free,m);
    }
    unsigned columnsAt(unsigned i,unsigned& free,const int* m)const{
        if(!free)return 0;
        auto& f=list[i];
        unsigned columns=strips?strips[i]:(nearby(f)?65535:1);
        if(columns==1)return 0;
        unsigned shown=ink?ink[i]:columns|1u;
        if(!shown)return 0;
        unsigned extra=shown==65535?15:(f.axis>>12)-1;
        if(extra>free)return 0;
        int x=f.center[0],y=f.center[1],z=f.center[2];
        // The conservative mesh test can accept a nearby quad that lies
        // almost entirely outside the viewport. Save the extra columns for
        // visible walls. Test the maximum of each clip-plane distance over
        // both half-edges of this square, in the hardware projection.
        auto center=[&](int k){
            return ((m[k]*x+m[k+4]*y+m[k+8]*z)>>7)+32*m[k+12];
        };
        auto abs=[](int v){return v<0?-v:v;};
        const int* a=f.plane()==2?m:m+8;
        const int* b=f.plane()==1?m:m+4;
        int w=center(3)+48;
        if(w+abs(a[3])+abs(b[3])<64*32)return false;
        for(int k=0;k<2;k++){
            int u=center(k);
            if(w+u+abs(a[3]+a[k])+abs(b[3]+b[k])<0||
               w-u+abs(a[3]-a[k])+abs(b[3]-b[k])<0)return false;
        }
        if(!(columns&1)){
            // With a nearly full polygon list, keep both halves
            // together and retain ordinary column precision.
            if(2*extra+1<=free)extra=2*extra+1;
            else columns|=1;
        }
        free-=extra;
        return columns|(shown<<16);
    }
    // Use the same command sequence on ARM9 and in the host decoder.
    // Once the first vertex sets all axes, the face normal is constant.
    template<class Send>static void drawColumns(const Face& f,unsigned runs,Send send,unsigned margins=0){
        auto pair=[](int a,int b){return uint16_t(a)|(unsigned(b)<<16);};
        int x=f.center[0],y=f.center[1],z=f.center[2];
        // Preserve the deliberately split floor seam. On ordinary
        // strips discard transparent bands but never move a UV edge.
        glasses::TileBounds crop((runs&1)?margins:0);
        bool across=splitU(f);
        int start=across?crop.u0:crop.v0,limit=across?crop.u1:crop.v1;
        int bottom=across?crop.v0:crop.u0,topEdge=across?crop.v1:crop.u1;
        unsigned cuts=(runs&65535)|65537;
        for(int i=0;i<16;){
            unsigned display=runs&(65536u<<i);
            int edge=i*16-128;
            unsigned col=i*16+8;
            cuts&=cuts-1;
            i=31-__builtin_clz(cuts&-cuts);
            if(!display||int(col)<start||int(col)>=limit)continue;
            int end=i*16-128;
            if(f.plane()==1){
                if(across){
                    send(0x04000488,col|(unsigned(bottom)<<16));
                    send(0x0400048c,pair(x-128+bottom,y));send(0x0400048c,uint16_t(z+edge));
                    send(0x04000498,pair(x-128+bottom,z+end));
                    send(0x04000488,col|(unsigned(topEdge)<<16));
                    send(0x04000498,pair(x-128+topEdge,z+end));
                    send(0x04000498,pair(x-128+topEdge,z+edge));
                }else{
                    send(0x04000488,(col<<16)|bottom);
                    send(0x0400048c,pair(x+edge,y));send(0x0400048c,uint16_t(z-128+bottom));
                    send(0x04000488,(col<<16)|topEdge);
                    send(0x04000498,pair(x+edge,z-128+topEdge));
                    send(0x04000498,pair(x+end,z-128+topEdge));
                    send(0x04000488,(col<<16)|bottom);
                    send(0x04000498,pair(x+end,z-128+bottom));
                }
            }else for(int part=runs&1?0:1;part>=0;--part){
                bool upper=!(runs&1)&&!part;
                int low=upper?0:bottom-128,high=part?-Joint::Gap:topEdge-128;
                // Keep the first upper sample inside its own row
                // despite the hardware divider's last fractional bit.
                unsigned uv=upper?129:bottom,top=128+high;
                if(f.plane()==2){
                    int left=x+edge,right=x+end;
                    send(0x04000488,col|(uv<<16));
                    send(0x0400048c,pair(left,y+low));send(0x0400048c,uint16_t(z));
                    send(0x04000494,pair(right,y+low));
                    send(0x04000488,col|(top<<16));
                    send(0x04000494,pair(right,y+high));
                    send(0x04000494,pair(left,y+high));
                }else{
                    int left=z+edge,right=z+end;
                    send(0x04000488,(col<<16)|uv);
                    send(0x0400048c,pair(x,y+low));send(0x0400048c,uint16_t(left));
                    send(0x04000488,(col<<16)|top);
                    send(0x0400049c,pair(y+high,left));
                    send(0x0400049c,pair(y+high,right));
                    send(0x04000488,(col<<16)|uv);
                    send(0x0400049c,pair(y+low,right));
                }
            }
        }
    }
    // The picture is already selected before any optional transfers.
    // On a slow camera pan the spare part of this VBlank can bring in
    // tiles just outside the leading edge. Never add another wait, or
    // disturb the image which is still displayed.
    static constexpr unsigned PerBlank=136,Directions=8,Tilts=3,Shots=Directions*Tilts;
    static constexpr unsigned Samples=DepthWords/3;
    int previousBearing=0;
    uint16_t *agenda=nullptr;
    unsigned course=Shots,offset=0;
    unsigned spareStart()const{return count<=Samples?2*count:count;}
    FEZ_LENS_SETUP void preparePan(){
        previousBearing=heading();
        agenda=nullptr;
        if(!cached()||count<Budget||spareStart()+Shots*256>DepthWords)return;
        unsigned slots=streams().first;
        unsigned total=bank.entry().patterns;
        if(total<=slots)return;
        memset(links,0,total*sizeof(*links));
        unsigned materials=0;
        for(unsigned j=0;j<count;j++){
            auto& f=list[j];
            int x=ScopeOrder::abs(f.center[0]),z=ScopeOrder::abs(f.center[2]);
            if(ScopeOrder::abs(f.height())>4*(x>z?x:z)+256)continue;
            if(links[f.texture])continue;
            links[f.texture]=1;
            if(++materials>slots)break;
        }
        if(materials<=slots)return;
        agenda=links+spareStart();
        course=Shots;
        int view=yaw,angle=pitch;
        auto turn=motion;
        motion={};
        unsigned next=Shots+1;
        for(unsigned k=0;k<Shots;k++){
            ScopeOrder::service();
            agenda[k]=next;
            unsigned cap=next+(DepthWords-spareStart()-next)/(Shots-k);
            yaw=k%Directions*(256/Directions);
            pitch=k<Directions?0:k<2*Directions?(count>16328?32:24):-24;
            select();
            draw([&](const Face& f){
                if(next<cap&&indices[f.texture]!=k){
                    indices[f.texture]=k;
                    agenda[next++]=f.texture;
                }
            });
        }
        agenda[Shots]=next;
        memset(indices,255,total*sizeof(*indices));
        yaw=view;pitch=angle;motion=turn;
    }
    // A cached atlas does not need the cartridge staging queue.
    // Two 16x16, 2-bit drawings share one 128-byte address and a
    // common lifetime. The palette and alpha of each remain separate.
    static constexpr unsigned Tiny=Slots,Upper=Slots*2,Empty=65535;
    static constexpr unsigned CompactBlank=124;
    static_assert(Slots==2048&&2*Slots<=Batch*sizeof(Pattern));
    uint16_t *mate=nullptr;
    unsigned allowance()const{return mate?CompactBlank:PerBlank;}
    static unsigned slotOf(unsigned address){return address&(Slots-1);}
    static unsigned textureBase(unsigned address){
        return (slotOf(address)<<4)|((address&Upper)>>9);
    }
    static unsigned paletteBase(unsigned address){
        return address&Tiny?(slotOf(address)<<2)|(address>>12):address*2;
    }
    static unsigned format(unsigned address){return address&Tiny?2:3;}
    static unsigned packEight(unsigned value){
        value=(value|(value>>2))&0x0f0f0f0f;
        value=(value|(value>>4))&0x00ff00ff;
        return uint16_t(value|(value>>8));
    }
    static void compress(Pattern& tile){
        auto word=reinterpret_cast<unsigned*>(tile.indices);
        for(unsigned j=0;j<16;++j){
            unsigned lo=packEight(word[2*j]),hi=packEight(word[2*j+1]);
            word[j]=lo|(hi<<16);
        }
        // Keep the four colours adjacent to the index stream for
        // the two uninterrupted bursts in transferTextures().
        for(unsigned j=0;j<4;++j)
            reinterpret_cast<Pixel*>(word+16)[j]=tile.palette[j];
    }
    FEZ_LENS_SETUP void preparePairs(){
        if(!agenda||mate)return;
        mate=reinterpret_cast<uint16_t*>(stage);
        memset(mate,255,Slots*sizeof(uint16_t));
        // The visibility map and all column cuts have already used the
        // unmodified indices. Only the private in-RAM copy is repacked.
        // Long shafts need more precomputed projection centres than
        // fit in skyFrame. Make that space by moving each used tile
        // toward the start of the partial atlas. Its offsets were
        // assigned in increasing material order by PartialAtlas::load.
        static_assert(2*LensPatterns<32768);
        unsigned cursor=0;
        for(unsigned i=0;i<bank.entry().patterns;++i){
            if(!(i&1023))ScopeOrder::service();
            auto tile=partial.get(patterns,i);
            if(!tile)continue;
            bool tiny=!tile->palette[4];
            if(tiny)compress(*const_cast<Pattern*>(tile));
            if(partial.data){
                auto dst=reinterpret_cast<uint8_t*>(const_cast<Pattern*>(partial.data))+cursor*80;
                if(dst!=reinterpret_cast<const uint8_t*>(tile))memmove(dst,tile,tiny?72:160);
                const_cast<uint16_t*>(partial.offset)[i]=cursor|(tiny?32768:0);
                cursor+=tiny?1:2;
            }
        }
        // Round up to full records for extraCenters()'s memory bound.
        if(partial.data)partial.size=(cursor+1)/2;
    }
    // Before pairing the partial offsets index full 160-byte tiles.
    // Paired offsets index 80-byte halves and carry the palette format
    // in the top bit. A compact tile only exposes 64+8 valid bytes.
    const void* uploaded(unsigned id)const{
        if(!mate||!partial.data)return partial.get(patterns,id);
        unsigned at=partial.offset[id];
        if(at==Empty)return nullptr;
        return reinterpret_cast<const uint8_t*>(partial.data)+(at&32767)*80;
    }
    bool small(unsigned id)const{
        return mate&&(patterns?!patterns[id].palette[4]:(partial.offset[id]&32768)!=0);
    }
    bool join(unsigned id,unsigned& open){
        if(open==Slots)return false;
        mate[open]=id;indices[id]=open|Tiny|Upper;
        open=Slots;return true;
    }
    void assign(unsigned id,bool tiny,unsigned& open){
        if(owner[hand]!=Empty)indices[owner[hand]]=Empty;
        if(mate&&mate[hand]!=Empty){
            indices[mate[hand]]=Empty;
            mate[hand]=Empty;
        }
        used[hand]=stamp;
        owner[hand]=id;
        indices[id]=hand|(tiny?Tiny:0);
        if(tiny)open=hand;
    }
    unsigned preload(unsigned n){
        int now=heading(),delta=int16_t(now-previousBearing);
        previousBearing=now;
        unsigned batch=allowance();
        if(!agenda||!delta||n>=batch||stamp<2)return n;
        unsigned part=pitch>12?1:pitch< -12?2:0;
        int lead=mate?44:part?64:24;
        int target=now+(delta<0?-lead:lead)*256;
        unsigned k=part*Directions+(((target+4096)&65535)>>13);
        if(k!=course){course=k;offset=agenda[k];}
        unsigned end=agenda[k+1];
        unsigned slots=streams().first;
        unsigned stop=n+120<batch?n+120:batch,open=Slots;
        unsigned limit=stamp>2?stamp-2:1;
        unsigned steps=0;
        while(offset<end){
            unsigned tex=agenda[offset];
            if(indices[tex]!=Empty){++offset;continue;}
            bool tiny=small(tex);
            if(tiny&&join(tex,open)){++offset;continue;}
            while(used[hand]>=limit){
                if(++hand==slots)hand=0;
                if(++steps>350)return n;
            }
            assign(tex,tiny,open);
            pending[n++]=tex;
            ++resident;++offset;
            if(++hand==slots)hand=0;
            if(n==stop)return n;
        }
        return n;
    }

    unsigned spare;
    unsigned cacheTextures(){
        unsigned slots=streams().first;
        if(++stamp>=65535){
            // Preserve the immediately preceding display even at wrap.
            for(unsigned j=0;j<slots;++j)used[j]=used[j]==65534;
            stamp=2;
        }
        // Count distinct old and new addresses during the existing walk.
        // Water and flowing outlets permanently own the end of the bank.
        unsigned n=0,previous=resident;
        resident=0;
        auto visible=submitted();
        spare=ceiling-ordered([&](const Face& f,unsigned i,unsigned k){
            visible[k]=i;
            unsigned address=indices[f.texture];
            if(address<32768){
                unsigned slot=slotOf(address);
                if(used[slot]==stamp)return;
                if(stamp>1&&used[slot]+1u==stamp)--previous;
                used[slot]=stamp;
                ++resident;
            }else if(address==Empty){indices[f.texture]=Empty-1;pending[n++]=f.texture;}
        });
        // Exhaust old, unreferenced addresses before ever touching the
        // previous frame. Any overlap is confined to the final batch.
        unsigned free=slots-resident-previous;
        unsigned open=Slots,moved=0;
        for(unsigned j=0;j<n;j++){
            unsigned id=pending[j];
            bool tiny=small(id);
            if(tiny&&join(id,open))continue;
            unsigned limit=stamp-(stamp>1&&moved<free);
            while(used[hand]>=limit)if(++hand==slots)hand=0;
            assign(id,tiny,open);
            pending[moved++]=id;
            if(++hand==slots)hand=0;
        }
        resident+=moved;
        return moved;
    }
    alignas(4) Pixel skyFrame[256*192];
#ifdef FEZ_FULL
    static void idle(){
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
        village::Interval wait(village::elapsedFrame.gpu);
#endif
        while(IO32(0x04000600)&(1u<<27)){}
    }
    // The animation is paused during inspection. Upload the current two
    // cels only once into the last 4 KiB of texture bank D. Tile eviction
    // protects those 32 addresses until we put the glasses away.
    void loadWater(Viewer& v){
        static_assert(sizeof v.bytes>=96*32&&sizeof v.bytes>=128*24);
        Pixel pal[4];water.palette(pal);
        uint8_t ids[4];
        for(unsigned i=0;i<4;i++)ids[i]=pal[i]?i+1:0;
        IO8(0x04000243)=0x80;IO8(0x04000244)=0x80;
        auto at=0x06880000+WaterSlot*32;
        IO16(at)=0;
        for(unsigned i=0;i<4;i++)IO16(at+2+2*i)=pal[i];
        for(int sheet=0;sheet<2;sheet++){
            int width=sheet?128:96,height=sheet?24:32;
            water.decode(sheet?water.foam:water.stream,v.bytes,ids);
            for(int y=0;y<height;y++)for(int x=0;x<width;x+=8){
                unsigned word=0;
                for(int k=0;k<8;k++)word|=unsigned(v.bytes[y*width+x+k])<<(4*k);
                IO32(0x0687f000+64*(sheet*32+y)+x/2)=word;
            }
        }
        IO8(0x04000243)=0x8b;IO8(0x04000244)=0x83;
    }
    void drawWater(){
        // 128x64, 16 colors, transparent index zero. A strip is two
        // blocks tall. Avoid the next cel even at the last sampler row.
        IO32(0x040004a8)=(WaterSlot<<4)|(4<<20)|(3<<23)|(3<<26)|(1<<29);
        IO32(0x040004ac)=WaterSlot*2;
        water.strips([&](float x,float z,float a,float b,bool foam){
            if(!foam&&c>=-4&&c<=4)return;
            int half=foam?1024:-768;
            int width=foam?128:96;
            int y0=foam?512:0;
            IO32(0x04000500)=1;
            for(int i=0;i<4;i++){
                bool right=i==1||i==2;
                int u=right?width*16-1:1;
                int v=y0+(i<2?1:int((a-b)*256+.5f)-1);
                int xx=int(x*256)+(right?half:-half)-eye[0]*16;
                int yy=int((i<2?a:b)*256)-eye[1]*16;
                int zz=int(z*256)-eye[2]*16;
                IO32(0x04000488)=unsigned(u)|(unsigned(v)<<16);
                IO32(0x0400048c)=uint16_t(xx)|(unsigned(yy)<<16);
                IO32(0x0400048c)=uint16_t(zz);
            }
            IO32(0x04000504)=0;
        });
    }

    void drawLiquid(const int* matrix){
        // The far clipping plane cuts a square 512 units across. Scaling
        // the first three columns keeps all coordinates within VTX_16.
        for(int i=0;i<16;++i)IO32(0x04000458)=matrix[i]*(i<12?4:1);
        IO32(0x040004a8)=0;
        IO32(0x040004a4)=(1u<<24)|(liquid.alpha<<16)|0xc0|(1<<12);
        IO32(0x04000480)=liquid.color;
        IO32(0x04000500)=1;
        for(int i=0;i<4;i++){
            int x=(i==1||i==2)?16384:-16384;
            IO32(0x0400048c)=uint16_t(x)|(unsigned(liquid.y)<<16);
            IO32(0x0400048c)=uint16_t(i<2?-16384:16384);
        }
        IO32(0x04000504)=0;
    }
    FEZ_LENS_SETUP void begin(const Game& g,Viewer& v){
        // Bank A becomes texture memory. Keep the last complete game
        // frame in B until the first polygon frame has been swapped in.
        if(!(IO16(0x0400000e)&0x800)){
            copy(MAIN+65536,v.pixels);
            blank();IO16(0x0400000e)=0x4884;
        }
        load(g,v);
        IO16(0x04000304)=0x820f;idle();
        v.residents.upload(reinterpret_cast<const uint32_t*>(skyFrame));
        auto& bg=sky();
        static_assert(256*64*sizeof(Pixel)+SkyPlanes::Capacity<=sizeof v.pixels);
        v.sky.horizon.raw=reinterpret_cast<uint8_t*>(v.pixels+256*64);
        bg.prepare(g,eye,v.sky);
        liquid.prepare(g,eye,v.sky.data);
        auto mask=bg.active()?bg.cover:nullptr;
        if(bg.layered){
            // The side bitmap only uses rows 0..191. Stage the lower
            // strip before the first swap while the old frame is visible.
            v.sky.strip(v.pixels,g,192,true,mask);
            for(unsigned i=0;i<256*64;i++)MAIN[65536+256*192+i]=v.pixels[i];
        }
        v.sky.strip(skyFrame,g,0,bg.layered,mask);
        v.sky.horizon.raw=nullptr;
        ScopeOrder::service();
        if(water.sheet)loadWater(v);
        if(streams().active)streams().upload(g.room(),reinterpret_cast<Pixel*>(v.bytes));
        IO16(0x04000060)=liquid.alpha||v.residents.blended?9:1;
        IO32(0x04000350)=0;
        IO16(0x04000354)=0x7fff;
        IO32(0x04000580)=0xbfff0000;
        IO32(0x04000440)=1;IO32(0x04000454)=0;
        IO16(0x04000008)=0;IO16(0x0400006c)=0;
        preparePan();
        prepareStrips();
        preparePairs();
    }
    __attribute__((always_inline))
    static inline void transferPairHalf(const unsigned* words,unsigned address,unsigned palette){
        asm volatile(
            "ldmia %[i]!,{r2-r9}\n"
            "stmia %[o]!,{r2-r9}\n"
            "ldmia %[i]!,{r2-r9}\n"
            "stmia %[o]!,{r2-r9}\n"
            "ldmia %[i],{r2,r3}\n"
            "stmia %[p],{r2,r3}\n"
            :[i]"+&r"(words),[o]"+&r"(address):[p]"r"(palette)
            :"r2","r3","r4","r5","r6","r7","r8","r9","memory");
    }
    void transferTextures(unsigned base,unsigned amount){
        IO8(0x04000240)=0x80;IO8(0x04000243)=0x80;IO8(0x04000244)=0x80;
        for(unsigned k=0;k<amount;k++){
            unsigned id=pending[base+k],index=indices[id],slot=slotOf(index);
            auto source=uploaded(id);
            auto words=reinterpret_cast<const unsigned*>(source?source:stage+k);
            unsigned address=slot<1024?0x06800000+slot*128:0x06860000+(slot-1024)*128;
            // Burst a complete 16x16 tile and its palette into the
            // inactive banks before the next 3D scan starts.
            unsigned palette=0x06880000+slot*32;
            if(index&Tiny){
                transferPairHalf(words,address,palette);
                if(mate[slot]!=Empty){
                    auto other=uploaded(mate[slot]);
                    transferPairHalf(reinterpret_cast<const unsigned*>(other),address+64,palette+8);
                }
                continue;
            }
            asm volatile(
                "ldmia %[i]!,{r2-r9}\n"
                "stmia %[o]!,{r2-r9}\n"
                "ldmia %[i]!,{r2-r9}\n"
                "stmia %[o]!,{r2-r9}\n"
                "ldmia %[i]!,{r2-r9}\n"
                "stmia %[o]!,{r2-r9}\n"
                "ldmia %[i]!,{r2-r9}\n"
                "stmia %[o]!,{r2-r9}\n"
                "ldmia %[i],{r2-r9}\n"
                "stmia %[p],{r2-r9}\n"
                :[i]"+&r"(words),[o]"+&r"(address):[p]"r"(palette)
                :"r2","r3","r4","r5","r6","r7","r8","r9","memory");
        }
        IO8(0x04000240)=0x83;IO8(0x04000243)=0x8b;IO8(0x04000244)=0x83;
    }
    static void translateY(const int* matrix,int band){
        for(int i=0;i<12;++i)IO32(0x04000458)=matrix[i];
        for(int i=0;i<4;++i)IO32(0x04000458)=bandTranslation(matrix,i,band);
    }
#ifdef FEZ_RETAIL
    void render(const Game& g,Viewer& v){
#else
    template<class Clock> void render(const Game& g,Viewer& v,Clock& clock){
#endif
        select();
        auto& bg=sky();
        auto frame=bg.window(v.sky.horizon,g.room().side,heading(),t,h);
        idle();
        unsigned n=cacheTextures();
        bool hidden=!(IO32(0x04000000)&8);
        // The last group fits between the start of VBlank and the
        // first scan of the new polygon list. Share its swap interval.
        // Source textures already in ARM9 RAM can go straight to
        // VRAM. Keep the smaller staging batch for cartridge reads.
        bool local=cached();
        if(!hidden)n=preload(n);
        unsigned batch=local?allowance():Batch;
        unsigned tail=hidden?0:n<batch?n:batch;
        for(unsigned base=0;base<n-tail;base+=batch){
            unsigned amount=n-tail-base;if(amount>batch)amount=batch;
            if(base)ScopeOrder::service();
            // Keep the banks mapped to the 3D engine during slow reads.
            if(!local)for(unsigned j=0;j<amount;j++)
                if(!fetch(atlas+sizeof(Pattern)*pending[base+j],stage+j,sizeof(Pattern)))fault(14);
            if(!hidden)blank();
            transferTextures(base,amount);
        }
        if(tail&&!local)for(unsigned j=0;j<tail;j++)
            if(!fetch(atlas+sizeof(Pattern)*pending[n-tail+j],stage+j,sizeof(Pattern)))fault(14);
        // Large turns can span two refreshes. Start the first upload
        // before drawing the sky, which only needs the final swap.
        bg.draw(v.sky,frame,heading(),elevation(),c,s,t,h);
        if(hidden)bg.configure();
        IO32(0x04000440)=0;
        int transform[16];lens.matrix(*this,transform);
        for(int entry:transform)IO32(0x04000458)=entry;
        IO32(0x040004a4)=(31<<16)|0xc0|(1<<12);
        IO32(0x04000480)=0x7fff;
        int band=0;
        auto ids=submitted();
        unsigned number=ceiling-spare;
        for(unsigned j=0;j<number;++j){
            if(j+Tail==number){
                // RAM_COUNT is a single 32-bit register. Its upper
                // half counts stored vertices after the FIFO drains.
                idle();
                protect((IO32(0x04000604)>>16)&8191,ceiling+reservedMargin,number,j,spare);
                if(j==number)break;
            }
            unsigned face=ids[j];
            const auto& f=list[face];
            if(f.band()!=band){band=f.band();translateY(transform,band);}
            int a=(f.plane()+1)%3,b=(f.plane()+2)%3;
            int w=f.tilesU(),h=f.tilesV();
            unsigned index=indices[f.texture];
            unsigned trim=bounds(f);
            IO32(0x040004a8)=textureBase(index)|(unsigned(w>1)<<16)|(unsigned(h>1)<<17)|(1<<20)|(1<<23)|(format(index)<<26)|(1<<29);
            IO32(0x040004ac)=paletteBase(index);
            IO32(0x04000500)=1;
            if(auto runs=spare&&(!strips||f.axis>=4096)?columnsAt(face,spare,transform):0){
                drawColumns(f,runs,[](unsigned reg,uint32_t value){IO32(reg)=value;},trim);
            }else if(!f.model()){
                // Axis-aligned faces have one invariant coordinate. Set
                // the first corner in full, then use the DS two-component
                // vertex commands on the three other corners. UVs retain
                // one full 16x16 texture period per original tile.
                int x=f.center[0],y=f.center[1],z=f.center[2];
                int u=w*128,v=h*128;
                unsigned left=(trim&15)*16,r=2*u-((trim>>4)&15)*16;
                unsigned top=((trim>>8)&15)*16,bottom=2*v-(trim>>12)*16;
                int loU=int(left)-u,hiU=int(r)-u,loV=int(top)-v,hiV=int(bottom)-v;
                top<<=16;bottom<<=16;
                auto pair=[](int a,int b){return uint16_t(a)|(unsigned(b)<<16);};
                IO32(0x04000488)=left|top;
                if(f.plane()==2){
                    IO32(0x0400048c)=pair(x+loU,y+loV);IO32(0x0400048c)=uint16_t(z);
                    IO32(0x04000488)=r|top;IO32(0x04000494)=pair(x+hiU,y+loV);
                    IO32(0x04000488)=r|bottom;IO32(0x04000494)=pair(x+hiU,y+hiV);
                    IO32(0x04000488)=left|bottom;IO32(0x04000494)=pair(x+loU,y+hiV);
                }else if(!f.plane()){
                    IO32(0x0400048c)=pair(x,y+loU);IO32(0x0400048c)=uint16_t(z+loV);
                    IO32(0x04000488)=r|top;IO32(0x0400049c)=pair(y+hiU,z+loV);
                    IO32(0x04000488)=r|bottom;IO32(0x0400049c)=pair(y+hiU,z+hiV);
                    IO32(0x04000488)=left|bottom;IO32(0x0400049c)=pair(y+loU,z+hiV);
                }else{
                    IO32(0x0400048c)=pair(x+loV,y);IO32(0x0400048c)=uint16_t(z+loU);
                    IO32(0x04000488)=r|top;IO32(0x04000498)=pair(x+loV,z+hiU);
                    IO32(0x04000488)=r|bottom;IO32(0x04000498)=pair(x+hiV,z+hiU);
                    IO32(0x04000488)=left|bottom;IO32(0x04000498)=pair(x+hiV,z+loU);
                }
            }else for(int i=0;i<4;i++){
                int dx=i==1||i==2,dy=i>>1;
                int p[3];
                for(int k=0;k<3;k++){
                    auto e=edges[f.model()][k];
                    p[k]=f.center[k]+(dx?e[a]:-e[a])+(dy?e[b]:-e[b]);
                }
                IO32(0x04000488)=(dx?255:1)|((dy?255:1)<<16);
                IO32(0x0400048c)=uint16_t(p[0])|(unsigned(p[1])<<16);
                IO32(0x0400048c)=uint16_t(p[2]);
            }
            IO32(0x04000504)=0;
        }
        if(band)translateY(transform,0);
        if(water.sheet)drawWater();
        streams().render(c,s);
        v.residents.render(c,s);
        v.residents.borders(transform);
        if(liquid.alpha)drawLiquid(transform);
        // F/G are independent of the hidden panorama. The very first
        // overlay may be staged before the geometry swap.
        if(hidden)bg.upload();
        IO32(0x04000540)=2;
#ifndef FEZ_RETAIL
        clock.swapping();
#endif
        blank();
        if(tail)transferTextures(n-tail,tail);
        if(hidden)copy(MAIN+65536,skyFrame);
        else bg.upload();
        IO32(0x04000030)=frame.sx;IO32(0x04000034)=frame.sy<<16;
        IO32(0x04000038)=frame.left;IO32(0x0400003c)=frame.top;
        IO16(0x0400000e)=bg.layered?0x6886:0x4886;
        // Blend the translucent 3D surface over the sky and stars.
        IO16(0x04000050)=liquid.alpha||v.residents.blended?0x0a41:0;
        IO32(0x04000000)=bg.active()?0x10b0d:0x1090d;
        if(hidden)prepareCenters();
    }
#endif
    bool returning=false;
    void stop(){
        // B is the sky. Leave the last complete polygon frame on top
        // while the first side view streams from the cartridge.
        returning=true;
        bank.resetView();
    }
#ifdef FEZ_FULL
    void present(Pixel* pixels,unsigned page,bool quick,const Game& g){
        if(!returning){
            copy(MAIN+65536*page,pixels);
            // The completed image is on the hidden page.
            // If DMA ended inside VBlank, allow the flip in this interval.
            // Reserve the last 16 scanlines for the register updates.
            unsigned line=IO16(0x04000006);
#ifdef FEZ_DS_ISLANDS
            // Borrow only the time still available before VBlank. On
            // a late frame leave the card alone. Recheck VCOUNT since
            // the SD service and physical cartridge can differ in speed.
            if(line<145&&g.faraway.landscape()){
                bank.approach(g.room().doors[g.portal].target,line<90?16384:8192);
                line=IO16(0x04000006);
            }
#endif
            if(!quick||line<192||line>=247)blank();
            return;
        }
        idle();blank();
        IO8(0x04000245)=0;IO8(0x04000246)=0;
        IO8(0x04000240)=0x81;IO8(0x04000243)=0x80;IO8(0x04000244)=0;
        copy(MAIN+65536*page,pixels);
        IO16(0x04000050)=0;
        IO32(0x04000000)=0x10805;
        returning=false;
    }
#endif
};
}
#undef FEZ_LENS_SETUP
