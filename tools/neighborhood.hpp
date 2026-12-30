#pragma once
#include <lz4hc.h>
#include "stationery.hpp"

#include <fstream>
#include <iterator>

// Only one scene is live at once. The introductory room, outdoor objects
// and each interior reuse the same DS RAM. All blocks ship inside ARM9.
static Block compress(Archive& out,const vector<uint8_t>& bytes,unsigned base=0) {
    require(bytes.size()+base<=WorkSize,"Scene too large for shared workspace");
    vector<char> buf(LZ4_compressBound(bytes.size()));
    int n=LZ4_compress_HC(reinterpret_cast<const char*>(bytes.data()),buf.data(),
                          bytes.size(),buf.size(),LZ4HC_CLEVEL_MAX);
    vector<uint8_t> back(bytes.size());
    require(n>0&&packed::decode(reinterpret_cast<const uint8_t*>(buf.data()),n,back.data(),back.size())
                &&back==bytes,"Scene decompression mismatch");
    return {out.add(buf.data(),n),unsigned(n),unsigned(bytes.size())};
}
// Quantize the original cameraTurn spline only once, at export.
static float cameraPhase(int tick,bool half){
    float t=1-bounded(tick*Tick/(half?.675f:.45f));
    t=1-t*t;
    bool second=t>.5f;
    float s=2*(second?1-t:t),ss=s*s;
    float x=half?1:.70710678f,z=half?0:.70710678f;
    float b=.5f*s+ss*(2-1.5f*s),c=.5f*ss*(s-1);
    float angle=atan2f(b*x+(half?0:c),1-b-c+b*z+(half?-c:0))*float(2/M_PI);
    return second?(half?2:1)-angle:angle;
}
struct District {
    Story story{};
    vector<Line> lines;
    vector<Pixel> ink{0};
    District(const string& dir) {
        auto f=openFile(dir+"/story.bin","rb");
        require(story.read(f.get()),"Invalid story.bin");
    }
    void speech(unsigned group,unsigned& first,unsigned& count) {
        int at=story.find(group);
        require(at>=0,"Resident has no dialogue");
        first=lines.size();count=0;
        for(unsigned j=at;j<story.count&&story.pages[j].group==group;++j) {
            auto& src=story.pages[j];
            Line text{};text.source=j;text.delay=unsigned(src.promptDelay()/Tick);text.focus=src.focus;text.wait=story.waitBefore[j];
            copy_n(src.name,24,text.name);
            auto dst=text.text;
            for(unsigned k=0;k<src.topLines;k++) {
                if(k)*dst++=' ';
                for(auto c:src.upper[k]) {if(!c)break; *dst++=c;}
            }
            lines.push_back(text);count++;
        }
    }
    void dialogue(const Room& r,Sprite s,Resident& a) {
        unsigned group=(r.info.location==World ? 200u : r.info.location==Village ? 100u : 300u+16*r.info.location)+s.npc();
        unsigned first,n;
        if(r.info.location==Village&&s.npc()==story.elder)group=Elder;
        speech(group,first,n);
        a.firstPage=first;a.pages=n;
    }
    void residents(Cast& cast,Archive& out,const Painter& g) {
        auto& r=g.room;
        vector<SpriteFrame> frames;
        vector<uint8_t> pixels;
        map<unsigned,unsigned> seen;
        vector<uint16_t> starts(r.info.clips);
        require(r.profileCount()<=MaxPatrols,"Patrol capacity");
        auto bake=[&](unsigned clip,uint16_t& first,uint16_t& duration) {
            auto id=seen.emplace(clip,frames.size());
            first=id.first->second;
            starts.at(clip)=first;
            auto n=r.clips[clip].count;
            if(id.second) {
                unsigned ticks=0;
                for(unsigned k=0;k<n;k++) {
                    auto f=r.frame(clip,k);
                    require(f.w<=64&&f.h<=32,"Unsupported village actor");
                    ticks+=max(1,int(round(f.seconds/Tick)));
                    frames.push_back({unsigned(pixels.size()),uint16_t(ticks),uint8_t(f.w),uint8_t(f.h)});
                    vector<uint8_t> raw;
                    for(int y=0;y<f.h;y++) for(int x=0;x<f.w;x++) {
                        auto p=g.texel(f.x+x,f.y+y);
                        Pixel color=(p&255)>=128?rgb(p>>24,(p>>16)&255,(p>>8)&255):0;
                        auto index=find(ink.begin(),ink.end(),color)-ink.begin();
                        if(index==int(ink.size()))ink.push_back(color);
                        require(index<256,"Resident palette overflow");
                        raw.push_back(index);
                    }
                    char buf[2200];uint8_t check[2048];
                    int size=LZ4_compress_HC(reinterpret_cast<char*>(raw.data()),buf,raw.size(),sizeof buf,12);
                    require(size>0&&packed::decode(reinterpret_cast<uint8_t*>(buf),size,check,raw.size())
                            &&equal(raw.begin(),raw.end(),check),"Resident frame decode");
                    pixels.push_back(size&255);pixels.push_back(size>>8);
                    pixels.insert(pixels.end(),buf,buf+size);
                }
            }
            duration=frames.at(first+n-1).end;
        };
        for(unsigned i=0;i<r.info.sprites;i++) {
            auto s=r.sprites[i];
            if(s.type!=Decoration&&s.type!=Npc)continue;
            require(cast.count<32,"Cast overflow");
            auto& a=cast.people[cast.count++];
            a.sprite=i;
            a.pos=s.pos;a.kind=s.type;a.npc=s.npc();a.voice=s.voice();
            a.dx=int(round(s.dx*16));a.dz=int(round(s.dz*16));
            a.flags=s.type==Decoration?r.planes[s.id>>24].doubleSided():s.animal();
            bake(s.idle,a.first,a.duration);
            if(s.type==Npc) {
                if(!s.animal())dialogue(r,s,a);
                if(s.patrol()){
                    a.slot=s.patrol();
                    auto& profile=r.profiles[s.patrol()-1];
                    for(auto clip:profile.clip)if(clip){
                        uint16_t begin,time;bake(clip,begin,time);
                    }
                    if(profile.clip[NpcClips::Walk]){
                        bake(profile.clip[NpcClips::Walk],a.walk,a.walkTime);
                    }
                }
                if(!s.animal())bake(s.talk,a.talk,a.talkTime);
            }
        }
        unsigned reserved=0;
        for(unsigned i=0;i<cast.count;i++){
            auto& actor=cast.people[i];
            unsigned size=0;
            vector<unsigned> nclips{actor.first};
            if(actor.slot)for(auto clip:r.profiles[actor.slot-1].clip)
                if(clip)nclips.push_back(starts[clip]);
            for(unsigned n:nclips){
                if(n>=frames.size())continue;
                for(auto f=&frames[n];;f++){
                    size=max(size,(f->w<=16?16u:f->w<=32?32u:64u)*(f->h<=16?16:32));
                    if(f+1==frames.data()+frames.size()||f[1].end<=f->end)break;
                }
            }
            reserved+=size;
        }
        if(r.info.location==World)printf("outside actor bytes %u\n",reserved);
        require(r.info.location==Village||(r.outside()?OutdoorBytes:IndoorBytes)+reserved<=(r.outside()?GoldTex:PaperTex),"Resident texture budget");
        cast.frames=out.add(frames);cast.pixels=out.add(pixels);
        if(r.profileCount()){
            cast.roles={out.add(r.sprites.data,r.info.sprites),out.add(r.profiles.data,r.profileCount()),
                out.add(r.clips.data,r.info.clips),out.add(r.frames.data,r.info.frames),out.add(starts)};
        }
    }
    void mapAndText(Pack& m,Archive& out,const string& dir) {
        for(int i=0;i<27;i++){
            m.turn[i]=lround(cameraPhase(i,false)*Steps);
            m.interiorTurn[i]=lround(cameraPhase(i,false)*InsideSteps);
        }
        for(int i=0;i<40;i++)m.crossing[i]=lround(cameraPhase(i,true)*InsideSteps);
        auto nav=openFile(dir+"/navigation.bin","rb");
        unsigned head[3];
        struct Tile {uint16_t x,y,w,h;} tiles[15];
        vector<uint16_t> atlas(1024*1024);
        require(fread(head,sizeof head,1,nav.get())==1&&head[0]==0x394d4e46&&
            !fseek(nav.get(),12*sizeof(Sequence),SEEK_CUR)&&fread(tiles,sizeof tiles,1,nav.get())&&
            !fseek(nav.get(),head[1]*sizeof(Vertex)+head[2]*2+256*512,SEEK_CUR)&&
            fread(atlas.data(),2,atlas.size(),nav.get())==atlas.size(),"Invalid navigation.bin");
        auto sample=[&](unsigned u,unsigned v){
            unsigned c=atlas.at((v/8*128+u/8)*64+spread(u)+2*spread(v));
            return Pixel(c&1?0x8000|(c>>11)|((c>>1)&992)|((c<<9)&31744):0);
        };
        require(m.info.location!=World||(m.paper.kind==TreasureMap&&m.paper.variant==0),"Missing boiler map");
        vector<Pixel> paper;
        for(auto tile:{tiles[1],tiles[3]}){
            require(tile.w==64&&tile.h==64,"Unexpected map page");
            for(int y=0;y<64;y++)for(int x=0;x<64;x++)paper.push_back(sample(tile.x+x,tile.y+y));
        }
        m.pagesOfMap=out.add(paper);
        unsigned parent=story.nodeCount;
        for(unsigned i=0;i<story.nodeCount;++i)if(story.nodes[i].level==World)parent=i;
        for(int i=0;i<=Homes;i++){
            unsigned level=m.info.location==World?(i==Homes?unsigned(World):m.rooms[i].info.location):
                           i==Homes?unsigned(Tower):unsigned(World);
            if(m.info.location!=World&&i&&i!=Homes)continue;
            auto node=find_if(story.nodes,story.nodes+story.nodeCount,[&](auto n){return n.level==level;});
            require(node!=story.nodes+story.nodeCount&&(m.info.location!=World||i==Homes||node->parent==parent),"Not a village node");
            constexpr int size=64;
            vector<Pixel> tile;
            for(int y=0;y<size;y++)for(int x=0;x<size;x++) {
                unsigned u=node->x+(2*x+1)*node->w/(size*2),v=node->y+(2*y+1)*node->h/(size*2);
                tile.push_back(sample(u,v)|0x8000);
            }
            auto b=reinterpret_cast<const uint8_t*>(tile.data());
            m.drawings[i]=compress(out,vector<uint8_t>(b,b+tile.size()*2));
        }
        auto& film=m.script;
        film.mail=story.mail;film.summit=story.summit;film.elder=story.elder;
        film.start=story.barycenter;film.start.y=story.villageSize.y+4;
        // The two village banks never use the two camera origins together.
        // On the flat approach, keep the exact hexahedron camera target.
        if(m.info.location==Village)film.start=story.hexa;
        copy_n(story.sights,3,film.sights);
        copy_n(story.letterPath,16,film.path);
        if(m.info.location==World)speech(DotIntro,film.firstDot,film.dotCount);
        if(m.info.location==Tower)speech(WorldMap,film.firstDot,film.dotCount);
        if(m.info.location==Village)speech(Elder,film.firstElder,film.elderCount);
        copy(ink.begin(),ink.end(),m.actorColors);
        auto font=openFile(dir+"/panel.bin","rb");
        Panel panel;
        require(panel.read(font.get()),"Invalid panel.bin");
        // The base script uses Cyrillic speaker IDs even in Latin editions.
        // Match the language bank's display names if this font lacks Cyrillic.
        if(!panel.find(u'Г')){
            static const pair<u16string,u16string> speakers[]={
#include "speaker_names.inc"
            };
            for(auto& line:lines)if(*line.name){
                for(auto& item:speakers)if(item.first==line.name){
                    require(item.second.size()<size(line.name),"Speaker name too long");
                    fill(begin(line.name),end(line.name),0);
                    copy(item.second.begin(),item.second.end(),line.name);
                    break;
                }
            }
        }
        m.pages=out.add(lines);
        if(m.info.location==Village){
            auto text=panel.text(Label::GEEZER_LETTER);
            m.script.letter=out.add(text,160);
            auto sheet=stationery(panel,story);
            film.stationery=out.add(sheet);
        }
        static_assert(sizeof(Glyph)==sizeof(LetterShape));
        vector<Glyph> glyphs;
        for(unsigned i=0;i<panel.count;i++) {
            auto g=panel.glyphs[i];
            if(g.code<128||(g.code>=0x400&&g.code<0x500))glyphs.push_back(g);
        }
        vector<Pixel> icons;
        for(auto kind:{Art::Cube,Art::Key,Art::B,Art::TinyKey}) {
            auto& pic=panel.picture(kind);
            int size=min(32,int(pic.w));
            require(pic.w==pic.h,"Square HUD icons expected");
            for(int y=0;y<size;y++)for(int x=0;x<size;x++){
                unsigned c=pic.color(x*pic.w/size,y*pic.h/size);
                icons.push_back((c&255)>=128?rgb(c>>24,(c>>16)&255,(c>>8)&255):0);
            }
        }
        m.icons=out.add(icons);
        for(auto& line:lines)for(auto str:{line.name,line.text})while(*str){
            require(any_of(glyphs.begin(),glyphs.end(),[&](auto g){return g.code==*str;}),"Missing letter");
            ++str;
        }
        m.glyphCount=glyphs.size();m.font=out.add(glyphs);
        printf("map: %d houses, %zu dialogue pages\n",m.info.location==Village?int(PrologueHomes):m.info.location==World?int(Homes):0,lines.size());
    }
};
// Changes are relative to the same projection origin as the base image.
// A zero skips a pixel; one clears it to the sky. All inks have bit 15 set.
static void change(Archive& out,Change& patch,const Painter& g,const vector<Pixel>& closed,int cx,int cy) {
    int l=g.width,t=g.height,r=0,b=0;
    for(int y=0;y<g.height;y++)for(int x=0;x<g.width;x++){
        int i=y*g.width+x;
        if(closed[i]==g.canvas[i])continue;
        l=min(l,x);r=max(r,x+1);t=min(t,y);b=max(b,y+1);
    }
    if(l>=r)return;
    patch.left=l-cx;patch.top=t-cy;patch.w=r-l;patch.h=b-t;
    require(patch.w*patch.h<=int(Change::Limit),"Large scenery change");
    vector<uint8_t> raw;
    for(int y=t;y<b;y++)for(int x=l;x<r;x++){
        int i=y*g.width+x;
        Pixel c=closed[i]==g.canvas[i]?0:g.canvas[i]?g.canvas[i]:1;
        raw.push_back(c);raw.push_back(c>>8);
    }
    patch.pixels=compress(out,raw);
}
static void interiorFrame(Painter& g,int pose,View& view,Archive& out,unsigned base,Change& lid,double offset=0) {
    const auto& r=g.room;
    double a=(pose+offset)*M_PI/(2*InsideSteps);
    double sn=sin(a),cs=cos(a);
    if(fabs(sn)<1e-6)sn=0;
    if(fabs(cs)<1e-6)cs=0;
    unsigned mask=(pose%InsideSteps||offset?16:1)<<(pose/InsideSteps);
    auto draw=[&](unsigned start,unsigned count,unsigned page,const Batch* opened=nullptr) {
        auto at=[&](unsigned j){
            unsigned i=page*PageSize+g.ix.at(j);auto p=g.point(i,16);auto v=g.v.at(i);
            if(opened)openLid(r,*opened,v);
            double x=v.x*.25-r.info.focus.x*16,z=v.z*.25-r.info.focus.z*16;
            p.x=g.width/2+x*cs-z*sn;
            p.y=g.height/2+r.info.focus.y*16-v.y*.25;
            p.d=x*sn+z*cs;
            return p;
        };
        for(unsigned j=start;j<start+count;j+=3)g.triangle(at(j),at(j+1),at(j+2));
    };
    auto render=[&](bool open){
        fill(g.canvas.begin(),g.canvas.end(),0);
        fill(g.depth.begin(),g.depth.end(),-1e9);
        for(unsigned i=0;i<r.info.batches;i++){
            auto b=r.batches[i];
            if(b.mask&mask)draw(b.start,b.count,b.page,open?&b:nullptr);
        }
        for(unsigned i=0;i<r.info.walls;i++){
            auto w=r.walls[i];
            if(w.nx*sn+w.nz*cs>0)draw(r.info.indices+6*i,6,0);
        }
    };
    render(false);
    int lo=g.width,hi=0,top=g.height,bottom=0;
    for(int y=0;y<g.height;y++)for(int x=0;x<g.width;x++)if(g.canvas[y*g.width+x]) {
        lo=min(lo,x);hi=max(hi,x+1);top=min(top,y);bottom=max(bottom,y+1);
    }
    require(lo>0&&top>0&&hi<g.width&&bottom<g.height&&hi>lo,"Interior outside frame");
    view.left=lo-g.width/2;view.top=top-g.height/2;
    view.w=hi-lo;view.h=bottom-top;
    vector<uint8_t> raw;
    for(int y=top;y<bottom;y++)for(int x=lo;x<hi;x++){
        auto c=g.canvas[y*g.width+x];
        raw.push_back(c);raw.push_back(c>>8);
    }
    for(int y=top;y<bottom;y++)for(int x=lo;x<hi;x++){
        int i=y*g.width+x;
        raw.push_back(g.canvas[i]?clamp(int(round(g.depth[i]/2))+128,1,255):0);
    }
    view.image=compress(out,raw,base);
    if(r.info.location==Parlor){
        auto closed=g.canvas;
        render(true);
        change(out,lid,g,closed,g.width/2,g.height/2);
    }
}
// Collapse the relief of each pickup face along its own normal. UVs and
// the six different textures come from the room's unplaced model.
static unsigned cubeFaces(Archive& out,Painter& g,unsigned tag,int size) {
    vector<Pixel> ink;
    for(unsigned n=0;n<g.room.info.batches;n++){
        auto b=g.room.batches[n];
        if(b.object!=tag)continue;
        for(int face=0;face<6;face++){
            int d=face%3,sign=face<3?-1:1;
            auto at=[&](unsigned j){
                unsigned i=b.page*PageSize+g.ix.at(j);
                auto p=g.point(i,16);auto v=g.v.at(i);
                int xyz[]={v.x,v.y,v.z};
                p.x=(size/2)+xyz[(d+1)%3]*.25;
                p.y=(size/2)+xyz[(d+2)%3]*.25;
                p.d=sign*xyz[d];p.r=p.g=p.b=1;
                return p;
            };
            for(int y=0;y<size;y++){
                fill_n(g.canvas.begin()+y*g.width,size,0);
                fill_n(g.depth.begin()+y*g.width,size,-1e9);
            }
            for(unsigned j=b.start;j<b.start+b.count;j+=3)g.triangle(at(j),at(j+1),at(j+2));
            for(int y=0;y<size;y++)for(int x=0;x<size;x++)ink.push_back(g.canvas[y*g.width+x]);
        }
    }
    require(ink.size()==unsigned(6*size*size),"Missing village collectible");
    for(auto at=ink.begin();at!=ink.end();at+=size*size)
        require(count_if(at,at+size*size,[](Pixel c){return c!=0;})>size*size/4,
                "Empty collectible face");
    return out.add(ink);
}
static void neighborhood(District& district,Pack& p,Archive& out,const Room& world,const string& dir) {
    unsigned bit=4;
    const bool prologue=world.info.location==Village;
    int count=prologue?PrologueHomes:Homes;
    require(world.info.portals==unsigned(count+!prologue),"Unexpected village door count");
    for(int view=0;view<Poses;view++){
        double a=view*(M_PI/2)/InsideSteps;
        p.insideAxis[view]={int(round(4096*cos(a))),int(round(4096*sin(a)))};
    }
    for(int i=0;i<count;++i) {
        auto d=world.doors[i];
        string name=sceneFiles[d.target],path=dir+"/"+name;
        auto f=openFile(path+".bin","rb"),tex=openFile(d.target==House?dir+"/atlas.bin":path+"-atlas.bin","rb");
        Room r;
        require(r.read(f.get())&&r.info.location==d.target&&r.info.portals==1&&
            r.doors[0].target==world.info.location&&r.doors[0].targetDoor==d.id&&r.doors[0].id==d.targetDoor&&
            !r.info.climbs&&!r.info.motions&&!r.shapeCount&&!r.info.liquid&&r.rotatable()!=prologue,"Invalid return route");
        require(r.info.tunnels==unsigned(d.target==Parlor),"Unexpected tunnel network");
        if(r.info.tunnels)p.fireplace=r.tunnels[0];
        Painter g(r,f.get(),tex.get(),512,384);
        if(prologue)require(!r.info.items&&r.front()==r.doors[0].side,"Unexpected flat interior");
        else {Surfaces t;t.import(g,dir);t.bake(out,p.scenes[i+1]);}
        auto& desc=p.rooms[i];
        require(r.info.secrets==unsigned(d.target==Parlor||d.target==Boiler),"Unexpected village secret");
        if(r.info.secrets) {
            desc.pattern=r.secrets[0];
            require(desc.pattern.item<r.info.items,"Missing secret item");
            desc.reward=r.items[desc.pattern.item];
            require(desc.reward.kind==AntiCube&&desc.reward.source()==FromCode,"Unknown secret reward");
            if(!p.antiFaces)p.antiFaces=cubeFaces(out,g,AntiMesh,16);
        }
        desc.info=r.info;desc.maxWidth=r.maxWidth;desc.minimumY=r.minimumY;
        desc.door=r.doors[0];desc.fragment=-1;
        memcpy(desc.planes,r.views,sizeof desc.planes);
        Archive local;local.bytes.clear();
        local.add(r.platforms.data,r.info.platforms);
        Cast cast{};
        district.residents(cast,local,g);
        require(cast.count<=1,"Unexpected extra indoor NPC");
        desc.resident=cast.people[0];desc.frames=cast.frames;desc.pixels=cast.pixels;
        desc.roles=cast.roles;
        for(unsigned j=0;j<r.info.items;++j){
            auto item=r.items[j];
            if(item.kind==GoldBit) {
                require(bit<8&&desc.fragment<0,"Too many house bits");
                desc.fragment=bit;p.bits[bit++]=item;
            }
            if(item.kind==Chest&&item.contained==SmallKey)p.keys[1]=item;
            if(item.kind==TreasureMap&&d.target==Boiler)p.paper=item;
        }
        // The unpacked view begins with 16-bit pixels just after the cast.
        while(local.bytes.size()%4)local.bytes.push_back(0);
        require(local.bytes.size()<=ActorBuffer,"No room for interior billboards");
        desc.data=compress(out,local.bytes);
        unsigned begin=out.bytes.size();
        // The pre-fez houses have a single authored view and no map or glasses.
        for(int j=0;j<Poses;j++)if(!prologue||j==int(r.front())*InsideSteps)
            interiorFrame(g,j,desc.views[j],out,desc.data.bytes,p.lidOpen[Angles+j]);
        printf("%s %u: %zu bytes, %u at rest\n",name.c_str(),d.id,out.bytes.size()-begin,desc.data.bytes);
    }
    if(!prologue)require(bit==8&&p.keys[1].kind==Chest,"Missing house item");
}
