#pragma once
#include "horizontal.hpp"
#include <tuple>
// Project each source triangle into its own surface plane, retaining all
// depths, including surfaces that are invisible in all four side views.
#include "facets.hpp"
struct Surfaces : Facets {
    // Keep movable parts apart even when they share the very same texels
    // with the frame behind them. Tags 1..Homes are door indices plus one.
    enum { Inset=Homes+1, Gate, Cover, Rotor, Lift, Paint=Lift+4, Reverse, Top=65536, Bottom };
    // Join adjacent opaque texels before the camera inset is applied.
    // Only surfaces that survive every door, chest, rotor and lift state
    // can be used as occluders. Work entirely from the final DS tile bits.
    template<class Groups>
    static void shields(const vector<Square>& quads,const Groups& tags,bool mixed,vector<uint8_t>& bitmap){
        using Plane=tuple<int,int,int>;
        map<Plane,vector<const Square*>> planes;
        for(unsigned i=0;i<quads.size();++i){
            if(tags[i]&&tags[i]!=Inset&&tags[i]<Paint)continue;
            auto& q=quads[i];
            planes[{q.material&3,q.plane,q.material&(Square::Positive|Square::Negative)}].push_back(&q);
        }
        vector<Shield> areas;
        for(auto& entry:planes){
            auto [axis,d,side]=entry.first;
            int x0=128,y0=128,x1=-128,y1=-128;
            for(auto q:entry.second){
                x0=min(x0,int(q->a));y0=min(y0,int(q->b));
                x1=max(x1,q->a+1);y1=max(y1,q->b+1);
            }
            int width=8*(x1-x0),height=8*(y1-y0);
            vector<uint8_t> grid(width*height);
            for(auto q:entry.second){
                unsigned w=(q->uv&Square::Full)?16:8,cell=q->uv&8191;
                unsigned bits=(mixed&&cell>=Scene::WideCells)?2:4;
                int base=bits==2?(cell+Scene::WideCells)*16:cell*32;
                auto visible=[&](unsigned x,unsigned y){
                    unsigned idx=(y*w/16)*w+(q->material&Square::Mirror?15-x:x)*w/16;
                    return (bitmap.at(base+idx*bits/8)>>(idx*bits%8))&((1u<<bits)-1);
                };
                for(int y=0;y<16;y+=2)for(int x=0;x<16;x+=2){
                    if(visible(x,y)&&visible(x+1,y)&&visible(x,y+1)&&visible(x+1,y+1))
                        grid.at(((q->b-y0)*8+y/2)*width+(q->a-x0)*8+x/2)=1;
                }
            }
            for(int y=0;y+5<=height;++y)for(int x=0;x+5<=width;++x){
                if(!grid[y*width+x])continue;
                int w=0,h=0,limit=min(127,width-x);
                for(int j=0;j<min(127,height-y);++j){
                    int n=0;
                    while(n<limit&&grid[(y+j)*width+x+n])++n;
                    if(n<5)break;
                    limit=n;
                    if(j>=4&&n*(j+1)>w*h){w=n;h=j+1;}
                }
                if(!w)continue;
                for(int j=0;j<h;++j)fill_n(grid.begin()+(y+j)*width+x,w,0);
                // A whole independent square is covered by the per-tile pass.
                if(!(x%8)&&!(y%8)&&w==8&&h==8)continue;
                require(d>=-8192&&d<8192,"Occlusion plane");
                areas.push_back({int16_t(d*4+axis),int16_t(x0*16+x*2),int16_t(y0*16+y*2),
                    uint8_t(w+(side&Square::Positive?128:0)),uint8_t(h+(side&Square::Negative?128:0))});
            }
        }
        printf("Static occluders %zu\n",areas.size());
        if(areas.size()>Shield::Max){
            stable_sort(areas.begin(),areas.end(),[](auto& a,auto& b){return a.area()>b.area();});
            areas.resize(Shield::Max);
        }
        if(!areas.empty()){
            auto p=reinterpret_cast<const uint8_t*>(areas.data());
            bitmap.insert(bitmap.end(),p,p+areas.size()*sizeof(Shield));
        }
    }
    void import(const Painter& g,const string& dir) {
        auto& r=g.room;
        outside=r.outside();
        bool tower=r.info.location==Tower;
        auto owner=[&](unsigned tag) {
            if(tag==Static)return 0;
            if(tower&&tag>=Moving&&tag<Moving+4)return int(Lift+tag-Moving);
            if(tower&&tag==2)return int(Gate);
            if(tag<=Homes)return int(tag);
            if(tag==Homes+1&&outside)return int(Gate);
            if(tag>=Recess&&tag<Recess+Homes)return int(Inset);
            if(tag==Dynamic)return int(Rotor);
            if(tag>=Lid&&tag<Lid+r.info.items&&r.items[tag-Lid].kind==Chest)return int(Cover);
            throw runtime_error("Unmapped village object "+to_string(tag));
        };
        auto draw=[&](unsigned start,unsigned count,unsigned page){
            auto get=[&](unsigned j)->const Vertex&{return g.v.at(page*PageSize+g.ix.at(j));};
            for(unsigned j=start;j<start+count;j+=3)triangle(get(j),get(j+1),get(j+2),r.info.atlas,g.tex);
        };
        for(unsigned i=0;i<r.info.batches;i++){
            auto b=r.batches[i];
            if(!b.mask)continue; // unplaced pickup models
            layer=owner(b.object);
            if(outside&&(b.mask&0x100)){
                require(!layer&&(b.mask&15),"Unrecognized wall detail");
                layer=b.mask&3?Paint:Reverse;
            }
            draw(b.start,b.count,b.page);
        }
        for(unsigned i=0;i<r.info.walls;++i){
            layer=g.frontWall(i)?Paint:Reverse;
            draw(r.info.indices+6*i,6,0);
        }
        layer=0;
        if(!outside)return;
        auto f=openFile(dir+"/perspective.bin","rb");
        horizontal::Entry e{};horizontal::Header h{};
        auto data=make_unique<horizontal::Data>();
        vector<Vertex> vv(horizontal::MaxQuads*4);
        vector<uint32_t> tex(512*512);
        require(horizontal::locate(f.get(),r.info.location,e)&&e.offset&&
            horizontal::read(f.get(),e,h,*data,vv.data(),tex.data(),r.bodyCount),"Village horizontal faces missing");
        for(unsigned n=0;n<h.models;n++){
            auto& m=data->models[n];
            for(unsigned j=m.first;j<m.first+m.count;j++){
                auto& p=data->placements[j];
                layer=owner(p.owner);
                // The authored top and underside occupy separate layers.
                // Keep moving and removable parts under their own owners.
                if(!layer)layer=m.up?Top:Bottom;
                for(unsigned q=m.start;q<m.start+m.quads;q++){
                    Vertex z[4];
                    for(int i=0;i<4;i++){
                        auto& a=z[i];a=vv[q*4+i];
                        a.x+=p.x;a.y+=p.y;a.z+=p.z;
                        a.r=p.color[0];a.g=p.color[1];a.b=p.color[2];
                    }
                    triangle(z[0],z[1],z[2],512,tex);
                    triangle(z[0],z[2],z[3],512,tex);
                }
            }
        }
    }
    void summit(const string& path) {
        auto f=openFile(path,"rb");
        Vec3 pos;uint8_t rgba[256][4];
        require(fread(&pos,sizeof pos,1,f.get())&&fread(rgba,sizeof rgba,1,f.get())&&
                pos.x==33.5f&&pos.y==52&&pos.z==32.5f,"Invalid summit decal");
        marking={Top,1,int(pos.y*16),int(pos.z),int(pos.x)};
        auto& tile=faces.at(marking);
        for(int z=0;z<16;z++)for(int x=0;x<16;x++){
            auto c=rgba[z*16+x];
            if(c[3])tile[x*16+z]=rgb(c[0],c[1],c[2]);
        }
    }
    // A and D form a single 512 x 1024 indexed texture. Reuse 4-bit
    // patterns independently from their lighting and palette.
    void bake(Archive& out,Scene& scene){
        require(!sloped,"Non-axial geometry needs an additional primitive");
        flatten();
        std::map<LocationKey,bool> plain;
        for(auto& q:faces){
            auto [key,d,z,x,y]=q.first;
            if(key)continue;
            LocationKey a{Paint,d,z,x,y},b{Reverse,d,z,x,y};
            if(faces.count(a)&&!faces.count(b))plain[b]=true;
            if(faces.count(b)&&!faces.count(a))plain[a]=true;
        }
        coat(Paint,Reverse);
        auto terrain=[&](LocationKey key){return !get<0>(key)||get<0>(key)>=Top||plain.count(key);};
        using Indices=array<uint8_t,256>;
        map<Indices,unsigned> patterns;
        map<Palette,unsigned> paletteIds;
        vector<Palette> palettes;
        vector<Indices> images;
        vector<Square> quads;
        vector<int> priority;
        vector<bool> detailed;
        // Two opposing walls often have the same indices reflected
        // horizontally. Mirror UVs instead of spending two texture cells.
        auto canonical=[](auto& tile,unsigned width){
            auto flipped=tile;
            for(unsigned row=0;row<tile.size();row+=width)
                reverse(flipped.begin()+row,flipped.begin()+row+width);
            if(flipped>=tile)return false;
            tile=flipped;
            return true;
        };
        vector<unsigned> tags;
        // A mask contains at most 15 opaque colours. Split richer walls
        // into disjoint masks so a small mark can never merge with its
        // background. Reserve their palettes before the terrain pass.
        map<LocationKey,vector<Patch>> exact;
        for(auto& [key,patch]:faces){
            auto tag=get<0>(key);
            if(outside&&terrain(key)&&key!=marking)continue;
            Patch remaining=patch;
            for(;;){
                auto pal=colors(remaining);
                if(paletteIds.emplace(pal,palettes.size()).second)palettes.push_back(pal);
                if(outside&&tag&&tag<Paint)break;
                auto& part=exact[key].emplace_back();
                bool more=false;
                for(int j=0;j<256;j++)if(auto c=remaining[j]){
                    if(pal[nearest(c,pal)]==c){part[j]=c;remaining[j]=0;}
                    else more=true;
                }
                if(!more)break;
            }
        }
        require(palettes.size()<=2032,"Too many detail colours");
        auto append=[&](LocationKey key,const Patch& patch){
            auto [tag,d,z,x,y]=key;
            auto p=colors(patch);
            auto it=paletteIds.emplace(p,palettes.size());
            if(it.second){
                if(palettes.size()<2032)palettes.push_back(p);
                else {
                    int best=1<<30;
                    for(unsigned k=0;k<palettes.size();k++){
                        int score=0;
                        for(auto c:p)if(c)score+=distance(c,palettes[k][nearest(c,palettes[k])]);
                        if(score<best){best=score;it.first->second=k;}
                    }
                    p=palettes[it.first->second];
                }
            } else p=palettes[it.first->second];
            Indices tile{};
            for(int j=0;j<256;j++)tile[j]=nearest(patch[j],p);
            // Merge near-identical shades only on ordinary terrain to
            // leave high resolution for painted surfaces and mechanisms.
            if(outside&&terrain(key)&&key!=marking){
                uint8_t aliases[16]{};
                int count[16]{};
                for(auto c:tile)count[c]++;
                for(int j=1;j<16;j++){
                    int best=j;
                    for(int k=1;k<16;k++)if(count[k]>count[best]&&distance(p[j],p[k])<=40)best=k;
                    aliases[j]=best;
                }
                for(auto& c:tile)c=aliases[c];
            }
            bool mirror=canonical(tile,16);
            auto [entry,fresh]=patterns.emplace(tile,images.size());
            if(fresh){images.push_back(tile);priority.push_back(0);detailed.push_back(false);}
            unsigned i=entry->second;
            // Keep thin features and repeated patterns at native resolution.
            int edges=0;
            for(int j=1;j<256;j++)if(tile[j]!=tile[j-1])edges+=!tile[j]||!tile[j-1]?4:1;
            priority[i]+=edges+20;
            if(!terrain(key))priority[i]+=100000;
            if((tag>=Paint&&!terrain(key))||key==marking||tag==Gate)detailed[i]=true;
            tags.push_back(tag);
            require(x>=-128&&x<128&&y>=-128&&y<128,"3D bounds");
            quads.push_back({int16_t(z),int8_t(x),int8_t(y),uint16_t(i),uint16_t(it.first->second*4+d+(mirror?Square::Mirror:0))});
        };
        for(auto& [key,patch]:faces){
            auto masks=exact.find(key);
            if(masks==exact.end())append(key,patch);
            else for(auto& part:masks->second)append(key,part);
        }
        require(quads.size()<=WorkSize/sizeof(Square),"Glasses unpacking area");
        if(quads.size()>Geometry::Max){
            // Exact sweep over every possible rounded eye height. Static
            // tops become visible from two trixels below. Undersides
            // leave the active set three trixels above their plane.
            map<int,int> changes;
            int n=0;
            for(unsigned j=0;j<quads.size();j++){
                auto& q=quads[j];
                if(tags[j]==Top||tags[j]==Bottom)
                    require((q.material&3)==1,"Horizontal face normal");
                if(tags[j]==Top)++changes[q.plane-2];
                else{
                    ++n;
                    if(tags[j]==Bottom)--changes[q.plane+3];
                }
            }
            int peak=n;
            for(auto delta:changes){n+=delta.second;peak=max(peak,n);}
            require(peak<=int(Geometry::Max),"Visible 3D scene too large");
            printf("Tower %zu faces, at most %d at any eye height\n",quads.size(),peak);
        }
        unsigned bytes=outside?OutdoorBytes:IndoorBytes;
        vector<unsigned> order;
        for(unsigned i=0;i<images.size();++i)order.push_back(i);
        stable_sort(order.begin(),order.end(),[&](unsigned a,unsigned b){return detailed[a]!=detailed[b]?bool(detailed[a]):priority[a]>priority[b];});
        // A shared low-resolution sample should cost one cell even if
        // the original 16x16 patterns differed. Spend saved cells on detail.
        using Mini=array<uint8_t,64>;
        vector<Mini> mini(images.size());
        vector<bool> flipped(images.size());
        map<Mini,unsigned> used;
        for(unsigned i:order){
            for(int j=0;j<64;j++){
                unsigned k=j/8*32+j%8*2;
                auto pick=[&](int a){return images[i][k+a];};
                mini[i][j]=pick(17)?pick(17):pick(0)?pick(0):pick(1)?pick(1):pick(16);
            }
            flipped[i]=canonical(mini[i],8);
            used[mini[i]]++;
        }
        // Preserve the artwork at 16x16, including both windings that
        // share a plane with the underlying stone. When necessary, use
        // the last 1280 cells to address dense 4-colour images. Each
        // index is identical to the 4bpp value, including transparent 0.
        const unsigned critical=count(detailed.begin(),detailed.end(),true);
        unsigned full=0,space=used.size(),low=0;
        auto compact=[](const auto& t){return *max_element(t.begin(),t.end())<=3;};
        for(auto& q:used)low+=compact(q.first);
        constexpr unsigned normalCells=Scene::WideCells;
        constexpr unsigned smallCells=8192-normalCells;
        static_assert(normalCells*32+smallCells*16==OutdoorBytes);
        unsigned high=0;
        bool mixed=false;
        for(unsigned i:order){
            bool last=used[mini[i]]==1;
            unsigned cost=last?3:4;
            unsigned available=low-(last&&compact(mini[i]));
            unsigned wide=high+4*compact(images[i]);
            if(space+cost>bytes/32){
                if(!outside||(!mixed&&critical<=full))break;
                if(space+cost>normalCells+min(smallCells,available+wide))break;
                mixed=true;
            }
            space+=cost;low=available;high=wide;
            --used[mini[i]];++full;
        }
        scene.format=Scene::Channels|(mixed?Scene::Compact:0);
        unsigned flat=0,tiny=0;
        vector<uint16_t> uv(images.size());
        vector<uint8_t> bitmap(bytes);
        map<Mini,unsigned> small;
        for(unsigned n=0;n<order.size();n++){
            unsigned i=order[n];
            if(n>=full){
                auto [it,added]=small.emplace(mini[i],i);
                if(!added){uv[i]=uv[it->second];continue;}
            }
            unsigned span=n<full?4:1;
            bool narrow=mixed&&tiny+span<=smallCells&&
                       (n<full?compact(images[i]):compact(mini[i]));
            unsigned cell=narrow?normalCells+tiny:flat;
            if(narrow)tiny+=span;else flat+=span;
            require(!mixed||flat<=normalCells,"Terrain atlas");
            // Each square has its own hardware texture. Edge clamping
            // now holds the last pixel even at grazing angles.
            require(n>=full||!(cell&3),"Unaligned full-size texture");
            uv[i]=cell|(n<full?Square::Full:0);
            unsigned base=narrow?(cell+normalCells)*16:cell*32;
            for(unsigned j=0;j<span*64;j++){
                uint8_t c=n<full?images[i][j]:mini[i][j];
                if(narrow)bitmap.at(base+j/4)|=c<<(2*(j&3));
                else bitmap.at(base+j/2)|=c<<(4*(j&1));
            }
        }
        // Verify even the cells shared by reflected 8x8 tiles.
        for(unsigned n=0;n<order.size();++n){
            unsigned i=order[n],cell=uv[i]&8191;
            bool narrow=mixed&&cell>=normalCells;
            unsigned bits=narrow?2:4;
            unsigned base=narrow?normalCells*32+(cell-normalCells)*16:cell*32;
            require(bool(uv[i]&Square::Full)==(n<full),"Texture scale");
            for(unsigned j=0;j<(n<full?256u:64u);j++){
                unsigned c=(bitmap.at(base+j*bits/8)>>(j*bits%8))&((1u<<bits)-1);
                require(c==(n<full?images[i][j]:mini[i][j]),"Texture readback");
            }
        }
        require(critical<=full,("Village markings must stay at full resolution ("+
                to_string(critical)+" required, "+to_string(full)+" fit "+to_string(quads.size())+" faces "+to_string(images.size())+" individual)").c_str());
        for(unsigned j=0;j<quads.size();j++){
            auto& q=quads[j];
            if(tags[j]>=Paint)q.material|=(tags[j]==Paint||tags[j]==Top)?Square::Positive:Square::Negative;
            if(!(uv[q.uv]&Square::Full)&&flipped[q.uv])q.material^=Square::Mirror;
            q.uv=uv[q.uv]|(tags[j]==Cover?Square::Cover:tags[j]==Rotor?Square::Rotor:0);
        }
        if(outside)shields(quads,tags,mixed,bitmap);
        // Keep nearby surfaces together within each group.
        auto spatial=[](const Square& a){
            int d=a.material&3,v[3];v[d]=a.plane;v[(d+1)%3]=a.a*16;v[(d+2)%3]=a.b*16;
            return make_tuple(v[1]>>6,v[0]>>6,v[2]>>6,d,a.plane);
        };
        // Dynamic surfaces precede the backdrop at equal depth on the DS.
        // The panel ranges allow entry to the glasses with any visit mask.
        for(int j=0;j<=Homes;j++)
            scene.panels[j]=lower_bound(tags.begin(),tags.end(),j+1u)-tags.begin();
        auto sortRange=[&](unsigned a,unsigned b){
            sort(quads.begin()+a,quads.begin()+b,[&](auto& x,auto& y){return spatial(x)<spatial(y);});
        };
        sortRange(0,scene.panels[0]);
        auto boundary=[&](unsigned tag){return lower_bound(tags.begin(),tags.end(),tag)-tags.begin();};
        scene.gate[0]=boundary(Gate);scene.gate[1]=boundary(Gate+1);
        for(int i=0;i<=4;i++)scene.lift[i]=boundary(Lift+i);
        sortRange(scene.panels[Homes],scene.gate[0]);
        sortRange(scene.gate[1],scene.lift[0]);
        sortRange(scene.lift[4],quads.size());
        auto block=[&](auto& v){
            auto p=reinterpret_cast<const uint8_t*>(v.data());
            return compress(out,vector<uint8_t>(p,p+v.size()*sizeof(v[0])),0);
        };
        scene.count=quads.size();
        // A lane per byte keeps neighbouring planes and UVs together.
        vector<uint8_t> channels;
        channels.reserve(quads.size()*sizeof(Square));
        for(unsigned b=0;b<sizeof(Square);++b)for(auto& q:quads)
            channels.push_back(reinterpret_cast<const uint8_t*>(&q)[b]);
        scene.bitmap=block(bitmap);scene.squares=block(channels);scene.palettes=block(palettes);
        if(mixed)printf("Mixed atlas %u native markings, %u dense cells, %u standard cells\n",critical,tiny,flat);
        printf("3D %u faces, %u/%zu native, %zu palettes, %u + %u + %u bytes\n",scene.count,full,images.size(),palettes.size(),
               scene.bitmap.packed,scene.squares.packed,scene.palettes.packed);
    }
};
