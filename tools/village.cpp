#include "paint.hpp"
#include <map>

#include <cmath>
#include "terrain.hpp"
using namespace village;
static void openLid(const Room& room,const Batch& b,Vertex& v) {
    if(b.object<Lid||b.object>=Lid+room.info.items)return;
    const auto& item=room.items[b.object-Lid];
    require(item.kind==Chest,"Unknown lid owner");
    CoverPose lid;lid.set(item);
    int xyz[]={v.x*4,v.y*4,v.z*4};
    lid.open(xyz);
    v.x=(xyz[0]+2)>>2;v.y=(xyz[1]+2)>>2;v.z=(xyz[2]+2)>>2;
}
struct Terrain : Painter {
    Terrain(const Room& r,FILE* mesh,FILE* atlas) : Painter(r,mesh,atlas,W,H) {}
    void render(int view,int open=-1,int lift=-1,double offset=0) {
        double angle=(view+offset)*(M_PI/2)/Steps;
        double sn=sin(angle),cs=cos(angle);
        int mask=(view%Steps||offset?16:1)<<(view/Steps);
        fill(depth.begin(),depth.end(),-1e9);
        fill(canvas.begin(),canvas.end(),0);
        for(unsigned n=0;n<room.info.batches;n++) {
            auto b=room.batches[n];
            if(!(b.mask&mask))continue;
            if(lift>=0){if(b.object!=unsigned(Moving+lift))continue;}
            else if((b.object>=Moving&&b.object<GoldMesh)||
                    (b.object==1&&room.info.location!=Tower)||b.object>=Dynamic)continue;
            if(open==Homes+1&&b.object==Homes+1)continue;
            if(open>=0&&open<Homes&&b.object==unsigned(open+1))continue;
            auto at=[&](unsigned j){
                unsigned i=b.page*PageSize+ix.at(j); auto p=point(i,16); auto a=v.at(i);
                if(open==Homes)openLid(room,b,a);
                double x=a.x*.25-OriginX*Unit,z=a.z*.25-OriginZ*Unit;
                p.x=W*.5+x*cs-z*sn;
                p.y=Top*Unit-a.y*.25;
                p.d=x*sn+z*cs+((b.mask&0x100)?.25:0);
                return p;
            };
            for(unsigned j=b.start;j<b.start+b.count;j+=3)
                triangle(at(j),at(j+1),at(j+2));
        }
    }
};
struct Archive {
    vector<uint8_t> bytes=vector<uint8_t>(sizeof(Pack));
    template<class T> unsigned add(const T* p,unsigned n) {
        while(bytes.size()%4) bytes.push_back(0);
        unsigned start=bytes.size();
        auto src=reinterpret_cast<const uint8_t*>(p);
        if(n) bytes.insert(bytes.end(),src,src+n*sizeof(T));
        return start;
    }
    template<class T> unsigned add(const vector<T>& v) {return add(v.data(),v.size());}
};
// Run the donor's spiral and Dot filters at build time. Project only the
// moving tesseract into the DS viewport, leaving the terrain on one side.
static void dotFlight(const Room& world,Pack& m,Archive& out){
    auto game=make_unique<fez::Game>();
    auto& g=*game;
    g.location=World;
    g.room().info=world.info;
    g.room().side=world.doors[m.home].side;
    g.player.pos=world.doorway(m.home);
    g.act=Act::DotSpiral;g.page=-1;
    auto& d=g.tour;
    d.visible=true;d.scale=50;d.travel=1;
    d.from=m.script.start;
    d.current={world.info.width*.5f,d.from.y,world.info.depth*.5f};
    d.duration=fmaxf(.5f,(d.from.y-g.player.pos.y-.46875f)*.45f);
    vector<DotKey> keys;
    float pitch=g.room().zoom()*16.f/3;
    auto key=[](float v){
        long q=lroundf(v);
        require(q>=-32768&&q<=32767,"Dot projection out of range");
        return int16_t(q);
    };
    for(unsigned tick=0;;tick++){
        g.actTime=tick*Tick;
        g.spiral(tick?Tick:0);
        g.updateDot(Tick);
        if(tick%DotKey::Stride==0){
            float a=g.drawAngle()*float(M_PI/2);
            float x=(d.current.x-g.camera.x)*cosf(a)-(d.current.z-g.camera.z)*sinf(a);
            float y=d.current.y-g.camera.y;
            keys.push_back({key(x*pitch*(256.f/400)*256),key(y*pitch*(192.f/240)*256),
                            key(remainderf(d.yaw-g.drawAngle(),4.f)*float(M_PI/2)*4096)});
            if(g.actTime>=d.duration)break;
        }
    }
    m.script.flight=out.add(keys);
    m.script.flightCount=keys.size();
    printf("Dot spiral: %zu projection samples, %.3f s\n",keys.size(),d.duration);
}
static Block compress(Archive&,const vector<uint8_t>&,unsigned);
#include "look.hpp"
#include "weather.hpp"
#include "neighborhood.hpp"
struct Atlas {
    using Block=array<Pixel,64>;
    using Z=array<uint8_t,64>;
    map<Block,unsigned> blocks;
    map<Z,unsigned> zb;
    vector<uint16_t> tiles,zids;
    vector<uint32_t> index;
    vector<uint8_t> colors,rough;
    vector<Z> depths;
    unsigned store(const Block& block) {
        auto [it,fresh]=blocks.emplace(block,blocks.size());
        if(!fresh) return it->second;
        require(blocks.size()<=65536,"Too many terrain tiles");
        Pixel palette[64]; unsigned count=0,id[64];
        for(unsigned i=0;i<64;i++){
            unsigned j=0;
            while(j<count&&palette[j]!=block[i])j++;
            if(j==count) palette[count++]=block[i];
            id[i]=j;
        }
        unsigned bits=0;
        while((1u<<bits)<count)bits++;
        // A row of eight samples always occupies a whole number of bytes.
        if(colors.size()%2)colors.push_back(0);
        index.push_back((colors.size()<<9)|((count-1)<<3)|bits);
        for(unsigned i=0;i<count;i++){
            colors.push_back(palette[i]&255);colors.push_back(palette[i]>>8);
        }
        unsigned buffer=0,n=0;
        for(auto j:id) {
            buffer|=j<<n;n+=bits;
            if(n>=8){colors.push_back(buffer&255);n-=8;buffer>>=8;}
        }
        return it->second;
    }
    void add(Pack& m,const Terrain& g,int angle,int start=0,int finish=H) {
        if(!angle)store({});
        if(!(angle%Steps))m.depthBase[angle/Steps]=zids.size();
        for(int y=start;y<finish;y+=8) {
            int first=W,last=0;
            for(int j=0;j<8;++j)for(int x=0;x<W;++x)if(g.canvas[(y+j)*W+x]){
                first=min(first,x&~7); last=max(last,(x&~7)+8);
            }
            if(!last) first=0;
            m.strips[angle][y/8]={unsigned(tiles.size()),uint16_t(first/8),uint16_t((last-first)/8)};
            for(int x=first;x<last;x+=8) {
                Block b; Z z;
                int sum=0,count=0;
                for(int i=0;i<64;i++){
                    int p=(y+i/8)*W+x+i%8;
                    b[i]=g.canvas[p];
                    z[i]=b[i]?clamp(int(round(g.depth[p]/4))+128,1,255):0;
                    if(z[i]){sum+=z[i];++count;}
                }
                tiles.push_back(store(b));
                rough.push_back(count?sum/count:0);
                if(angle%Steps==0) {
                    auto [it,fresh]=zb.emplace(z,zb.size());
                    if(fresh)depths.push_back(z);
                    zids.push_back(it->second);
                }
            }
        }
    }
    void finish(Archive& out,Pack& m) const{
        m.tiles=out.add(tiles);m.index=out.add(index);m.colors=out.add(colors);
        m.depthIndex=out.add(zids);m.rough=out.add(rough);
        using Quad=array<uint8_t,16>;
        map<Quad,uint16_t> lookup;
        vector<uint16_t> split;
        vector<Quad> quads;
        for(auto& d:depths)for(int y:{0,4})for(int x:{0,4}) {
            Quad q{};
            for(int j=0;j<4;j++)copy_n(&d[(y+j)*8+x],4,&q[j*4]);
            auto [it,fresh]=lookup.emplace(q,quads.size());
            if(fresh)quads.push_back(q);
            split.push_back(it->second);
        }
        require(quads.size()<=65536,"Depth dictionary overflow");
        m.depths=out.add(split);m.depthBlocks=out.add(quads);
        printf("terrain %zu tiles, %zu bytes total with depth\n",index.size(),out.bytes.size());
    }
};
void hero(Pack& m,Archive& out,const Room& r) {
    vector<GomezLibrary::Cel> frames;
    vector<uint8_t> pixels;
    map<unsigned,unsigned> offsets;
    for(unsigned k=0;k<=DropTrile;k++) {
        if(k>CornerToBack&&k!=Die&&
           (r.info.location!=Village||k==Hurt||k==CrushX||k==CrushY||
            k==LiftHeavy||(k>=CarryHeavy&&k<=CarryHeavyExit)||k==ThrowHeavy))continue;
        auto c=Clip(k);
        m.ranges[k]={unsigned(frames.size()),r.count(c)};
        m.durations[k]=r.length(c);
        for(unsigned j=0;j<r.count(c);j++){
            auto a=r.cel(c,j);
            auto it=offsets.emplace((a.offset<<1)|unsigned(r.bare(c)),pixels.size());
            if(it.second) {
                auto p=gomez.pixels.data+a.offset;
                int size=a.frame.w*a.frame.h;
                require(size<=4096,"Hero frame too large");
                // Some pre-ceremony sheets share pixels with the dressed hero.
                // Mask the red tassel on bare frames as the source renderer does.
                vector<uint8_t> bare;
                if(r.bare(c)){
                    bare.assign(p,p+size);
                    for(auto& index:bare){
                        auto ink=gomez.palette[index];
                        if((ink>>24)>((ink>>16)&255)+40)index=0;
                    }
                    p=bare.data();
                }
                char buf[4200];
                int n=LZ4_compress_HC(reinterpret_cast<char*>(p),buf,size,sizeof buf,12);
                uint8_t test[4096];
                require(n&&packed::decode(reinterpret_cast<uint8_t*>(buf),n,test,size)&&
                        equal(p,p+size,test),"Bad compressed character");
                pixels.push_back(n&255);pixels.push_back(n>>8);
                pixels.insert(pixels.end(),buf,buf+n);
            }
            a.offset=it.first->second;
            frames.push_back(a);
        }
    }
    for(unsigned i=0;i<256;i++) {
        auto p=gomez.palette[i];
        if((p&255)>=128)m.palette[i]=rgb(p>>24,(p>>16)&255,(p>>8)&255);
    }
    m.heroFrames=out.add(frames);m.heroPixels=out.add(pixels);
}
// Rotate the isolated mesh at build time. Store vertical runs so the
// DS projects only visible columns, preserving depth around the tower.
void rotor(Pack& m,Archive& out,Terrain& g) {
    auto& r=g.room;
    require(r.bodyCount>=1&&r.bodies[0].actor==RotatingArt,"Expected village mill");
    auto b=r.bodies[0];
    m.hub=b.pivot;
    m.rotationSign=b.params[2]<0?-1:1;
    require(b.params[2]!=0,"Stationary windmill");
    m.rotationPeriod=unsigned(round(1/(fabsf(b.params[2])*Tick)));
    for(unsigned i=0;i<256;++i) {
        double a=i*M_PI/128;
        m.spin[i]={int(round(4096*cos(a))),int(round(4096*sin(a)))};
    }
    vector<Pixel> palette;
    Archive group;group.bytes.clear();
    auto start=out.bytes.size();
    // Group quarter-turns so LZ4 can share repeated blade patterns.
    for(unsigned n=0;n<MillSteps;n++) {
        unsigned phase=n/4+(n%4)*(MillSteps/4);
        const double a=phase*(b.params[2]<0?1:-1)*2*M_PI/MillSteps;
        double cs=cos(a),sn=sin(a);
        for(int y=0;y<96;y++){
            fill_n(g.canvas.data()+y*W,96,0);
            fill_n(g.depth.data()+y*W,96,-1e9);
        }
        for(unsigned i=0;i<r.info.batches;i++) {
            auto batch=r.batches[i];
            if(batch.object!=Dynamic)continue;
            auto at=[&](unsigned j) {
                unsigned k=batch.page*PageSize+g.ix[j];
                auto p=g.point(k,16); auto v=g.v[k];
                double x=v.x*.25-16*m.hub.x,y=16*m.hub.y-v.y*.25;
                p.x=48+x*cs-y*sn;
                p.y=48+x*sn+y*cs;
                p.d=v.z*.25-OriginZ*Unit;
                return p;
            };
            for(unsigned j=batch.start;j<batch.start+batch.count;j+=3)
                g.triangle(at(j),at(j+1),at(j+2));
        }
        vector<uint8_t> runs;
        for(int x=0;x<96;x++)for(int y=0;y<96;){
            if(!g.canvas[y*W+x]){y++;continue;}
            unsigned at=runs.size();
            int z=clamp(int(round(g.depth[y*W+x])), -127,127);
            runs.push_back(x);runs.push_back(y);runs.push_back(z+128);runs.push_back(0);
            while(y<96&&g.canvas[y*W+x]) {
                Pixel v=g.canvas[y*W+x];
                auto k=find(palette.begin(),palette.end(),v)-palette.begin();
                if(k==int(palette.size()))palette.push_back(v);
                require(k<256,"Mill palette exceeded");
                runs.push_back(k);y++;
            }
            runs[at+3]=runs.size()-at-4;
        }
        require(!runs.empty(),"Empty windmill mesh");
        runs.push_back(255);
        m.rotor[phase]=MillBase+group.add(runs);
        if((n+1)%MillGroup==0){
            m.mill[n/MillGroup]=compress(out,group.bytes,MillBase);
            group.bytes.clear();
        }
    }
    m.rotorPalette=out.add(palette);
    printf("mill: %zu bytes per %u poses\n",out.bytes.size()-start,MillSteps);
}
#include "journey.hpp"
#include "turns.hpp"
int main(int argc,char** argv) try {
    require(argc==4||argc==5,"Usage: village-pack DATA PACK INTRO [SUMMIT]");
    string dir=argv[1];
    if(argc==5&&string(argv[2])=="--turns"){makeTurns(dir,argv[3],argv[4]);return 0;}
    if(string(argv[2])=="--extra"){extra(dir,argv[3]);return 0;}
    Room room;
    auto mesh=openFile(dir+"/world.bin","rb");
    auto atlas=openFile(dir+"/world-atlas.bin","rb");
    require(gomez.load(argv[1])&&room.read(mesh.get()),"Invalid village");
    auto h=room.info;
    require(h.location==World&&room.rotatable()&&!h.motions&&!room.shapeCount,"Expected VILLAGEVILLE_3D");
    Terrain g(room,mesh.get(),atlas.get());
    Archive out; Pack m{};
    m.goldFaces=cubeFaces(out,g,GoldMesh,8);
    weather(m,out,g,dir);
    {Surfaces t;t.import(g,dir);
     if(argc==5)t.summit(argv[4]);
     else fprintf(stderr,"No original FEZ content supplied. Omitting summit floor marking.\n");
     t.bake(out,m.scenes[0]);}
    int home=room.entrance(4);
    Atlas pages;
    for(int view=0;view<Angles;view++){
        double a=view*(M_PI/2)/Steps;
        m.axis[view]={int(round(4096*cos(a))),int(round(4096*sin(a)))};
        g.render(view);pages.add(m,g,view);
        auto closed=g.canvas;
        g.render(view,Homes+1);
        change(out,m.gateOpen[view],g,closed,W/2,Top*Unit);
        for(int i=0;i<=Homes;i++) {
            if(i==home)continue;
            if(i<Homes) {
                unsigned face=room.doors[i].side,side=view/Steps;
                if(side!=face&&(!(view%Steps)||((side+1)&3)!=face))continue;
            }
            g.render(view,i);
            change(out,i==Homes?m.lidOpen[view]:m.doorsOpen[view][i],g,closed,W/2,Top*Unit);
        }
    }
    pages.finish(out,m);
    m.info=h;m.maxWidth=room.maxWidth;m.minimumY=room.minimumY;
    memcpy(m.views,room.views,sizeof m.views);
    require(home>=0&&room.doors[home].target==House3D,"House entrance missing");
    m.home=home;

    m.climbs=out.add(room.climbs.data,h.climbs);
    m.doors=out.add(room.doors.data,h.portals);
    hero(m,out,room);
    District district(dir);
    Archive stage;stage.bytes.clear();
    m.platforms=stage.add(room.platforms.data,h.platforms);
    district.residents(m.village,stage,g);
    require(stage.bytes.size()<=MillBase,"Village cast overlaps mill cache");
    rotor(m,out,g);
    require(stage.bytes.size()<=FirstSky,"No room for village billboards");
    m.field=compress(out,stage.bytes);
    ifstream intro(argv[3],ios::binary);
    vector<uint8_t> opening(istreambuf_iterator<char>(intro),{});
    require(opening.size()>2*Area*2,"Missing opening");
    m.opening=compress(out,opening);
    for(unsigned i=0;i<h.items;i++)if(room.items[i].kind==Chest&&room.items[i].contained==SmallKey)m.keys[0]=room.items[i];
    require(m.keys[0].kind==Chest,"Missing village key");
    printf("shared memory %u field, pack %zu before interiors\n",m.field.bytes,out.bytes.size());
    neighborhood(district,m,out,room,dir);
    district.mapAndText(m,out,dir);
    dotFlight(room,m,out);
    unsigned bits=0;
    for(unsigned i=0;i<h.items;i++)if(room.items[i].kind==GoldBit) {
        require(bits<4,"Unexpected extra bit");
        m.bits[bits++]=room.items[i];
    }
    require(bits==4,"Expected four cube bits");
    memcpy(out.bytes.data(),&m,sizeof m);
    // Validate the ARM9 unpacking path before writing a ROM, including
    // tiles with 33..64 colours where the palette count needs six bits.
    const auto& packed=*reinterpret_cast<const Pack*>(out.bytes.data());
    Field screen;screen.clear();
    alignas(4) Pixel unpacked[64];
    for(auto& [tile,id]:pages.blocks) {
        screen.decode(packed,id,unpacked,8);
        require(equal(tile.begin(),tile.end(),unpacked),"Terrain roundtrip failed");
    }
    auto file=openFile(argv[2],"wb");
    require(fwrite(out.bytes.data(),1,out.bytes.size(),file.get())==out.bytes.size()&&!fflush(file.get()),"Cannot write world");
    printf("%d views, %u supports, %u climbs, %u actors, %zu bytes\n",Angles,h.platforms,h.climbs,m.village.count,out.bytes.size());
} catch(const exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
