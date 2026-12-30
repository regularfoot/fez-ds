#pragma once
// Each outdoor scene replaces the same RAM region. Keep DS world coordinates
// unchanged so the player, camera and the exported motions share a basis.
static void liftFrame(Pack& p,Archive& out,Terrain& g,int a,int lift,double offset=0,int slot=-1){
    g.render(a,-1,lift,offset);
    int l=W,r=0,t=H,b=0;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++)if(g.canvas[y*W+x]){
        l=min(l,x);r=max(r,x+1);t=min(t,y);b=max(b,y+1);
    }
    if(l>=r)return;
    auto& v=p.lifts[lift][slot<0?a:slot];v.left=l;v.top=t;v.w=r-l;v.h=b-t;
    vector<uint8_t> data;
    for(int y=t;y<b;y++)for(int x=l;x<r;x++){
        int i=y*W+x;
        Pixel c=g.canvas[i];
        data.push_back(c);data.push_back(c>>8);
        data.push_back(c?clamp(int(round(g.depth[i]/4))+128,1,255):0);
    }
    require(data.size()<=32768,"Tower platform size");
    v.image=compress(out,data);
}
static unsigned keyFrames(Archive& out,Terrain& g){
    vector<Pixel> ink;
    for(unsigned n=0;n<g.room.info.batches;n++){
        auto b=g.room.batches[n];
        if(b.object!=KeyMesh)continue;
        for(int frame=0;frame<32;frame++){
            double cs=cos(frame*M_PI/16),sn=sin(frame*M_PI/16);
            for(int y=0;y<24;y++){
                fill_n(g.canvas.begin()+y*g.width,24,0);
                fill_n(g.depth.begin()+y*g.width,24,-1e9);
            }
            auto at=[&](unsigned j){
                unsigned i=b.page*PageSize+g.ix.at(j);auto v=g.v.at(i);
                auto p=g.point(i,16);
                p.x=12+.25*(v.x*cs-v.z*sn);p.y=12-.25*v.y;
                p.d=v.x*sn+v.z*cs;p.r=p.g=p.b=1;
                return p;
            };
            for(unsigned j=b.start;j<b.start+b.count;j+=3)g.triangle(at(j),at(j+1),at(j+2));
            for(int y=0;y<24;y++)for(int x=0;x<24;x++)ink.push_back(g.canvas[y*g.width+x]);
        }
    }
    require(ink.size()==32*24*24&&any_of(ink.begin(),ink.end(),[](auto c){return c!=0;}),"Missing key");
    return out.add(ink);
}
static void packVase(Pack& m,Archive& out,Terrain& g){
    auto& r=g.room;
    require(r.bodyCount==2&&r.bodies[1].actor==Vase&&r.shapeCount==1&&
            r.movingRange[1]==1&&r.movingRange[4]==1,"Unexpected village physics bodies");
    Vec3 center=m.script.vase=r.bodies[1].pos;
    constexpr int size=16;
    for(int y=0;y<size;y++){
        fill_n(g.canvas.begin()+y*g.width,size,0);
        fill_n(g.depth.begin()+y*g.width,size,-1e9);
    }
    for(unsigned n=0;n<r.info.batches;n++){
        auto b=r.batches[n];
        if(b.object!=Dynamic+1||!(b.mask&1))continue;
        auto at=[&](unsigned j){
            unsigned i=b.page*PageSize+g.ix.at(j);auto v=g.v.at(i);
            auto p=g.point(i,16);
            p.x=8+.25*v.x-center.x*16;p.y=8+center.y*16-.25*v.y;
            p.d=v.z*.25;
            return p;
        };
        for(unsigned j=b.start;j<b.start+b.count;j+=3)g.triangle(at(j),at(j+1),at(j+2));
    }
    vector<Pixel> ink;
    for(int y=0;y<size;y++)for(int x=0;x<size;x++)ink.push_back(g.canvas[y*g.width+x]);
    require(count_if(ink.begin(),ink.end(),[](auto p){return p!=0;})>50,"Empty vase");
    m.script.vasePixels=out.add(ink);
}
static void extra(const string& dir,const string& name){
    bool tower=name=="tower";
    require(tower||name=="village","Unexpected extra level");
    Room room;
    auto mesh=openFile(dir+"/"+name+".bin","rb"),tex=openFile(dir+"/"+name+"-atlas.bin","rb");
    require(gomez.load(dir.c_str())&&room.read(mesh.get()),"Extra level data");
    auto h=room.info;
    require(h.location==(tower?Tower:Village)&&h.motions<=4,"Extra location");
    Terrain g(room,mesh.get(),tex.get());
    Archive out;Pack m{};
    m.info=h;m.maxWidth=room.maxWidth;m.minimumY=room.minimumY;
    memcpy(m.views,room.views,sizeof m.views);
    weather(m,out,g,dir);
    if(tower){
        m.goldFaces=cubeFaces(out,g,GoldMesh,8);
        require(h.items==8,"Tower bits");
        copy_n(room.items.data,8,m.bits);
        Surfaces geo;geo.import(g,dir);geo.bake(out,m.scenes[0]);
    }else{
        require(h.items==1&&room.items[0].kind==SmallKey,"Missing prologue key");
        m.keys[0]=room.items[0];
        m.script.keyFrames=keyFrames(out,g);
        packVase(m,out,g);
        auto f=room.frame(LetterTube,0);
        require(f.w==16&&f.h==16,"Letter tube size");
        vector<Pixel> tube;
        for(int y=0;y<16;y++)for(int x=0;x<16;x++){
            unsigned c=g.texel(f.x+x,f.y+y);
            tube.push_back((c&255)>128?rgb(c>>24,(c>>16)&255,(c>>8)&255):0);
        }
        m.script.capsule=out.add(tube);
    }
    Atlas pages;
    for(int j=0;j<Angles;j++){
        int a=tower?j:0;
        double radians=a*(M_PI/2)/Steps;
        m.axis[j]={int(round(4096*cos(radians))),int(round(4096*sin(radians)))};
        if(!tower&&j)continue;
        g.render(a);pages.add(m,g,j);
        for(unsigned i=0;i<h.motions;i++)liftFrame(m,out,g,j,i);
    }
    if(!tower){
        require(h.portals==PrologueHomes&&room.doors[0].target==House,"Unexpected first village");
        const auto closed=g.canvas;
        for(int i=1;i<PrologueHomes;i++){
            g.render(0,i);
            change(out,m.doorsOpen[0][i],g,closed,W/2,Top*Unit);
            require(m.doorsOpen[0][i].w!=0,"Missing flat door panel");
        }
    }
    pages.finish(out,m);
    m.climbs=out.add(room.climbs.data,h.climbs);
    m.doors=out.add(room.doors.data,h.portals);
    m.motions=out.add(room.motions.data,h.motions);
    m.movable=out.add(room.movable.data,room.movingRange[4]);
    copy_n(room.movingRange,5,m.movingRange);
    hero(m,out,room);
    District district(dir);
    Archive stage;stage.bytes.clear();
    m.platforms=stage.add(room.platforms.data,h.platforms);
    district.residents(m.village,stage,g);
    for(unsigned j=0;j<256;j++){
        double a=j*M_PI/128;
        m.spin[j]={int(round(4096*cos(a))),int(round(4096*sin(a)))};
    }
    m.rotationPeriod=1;
    if(!tower){
        require(stage.bytes.size()<=MillBase,"Prologue overlaps mill cache");
        rotor(m,out,g);
        for(unsigned k=0;k<h.sprites;k++){
            auto s=room.sprites[k];
            if(s.type==Npc&&s.npc()==district.story.elder)m.script.insertAt=3+3.9375f/s.speed;
        }
        require(m.script.insertAt>3,"Missing letter sender");
    }
    require(stage.bytes.size()<=FirstSky,"No room for tower billboards");
    m.field=compress(out,stage.bytes);
    if(!tower)neighborhood(district,m,out,room,dir);
    district.mapAndText(m,out,dir);
    memcpy(out.bytes.data(),&m,sizeof m);
    auto file=openFile("build/"+name+".pack","wb");
    require(fwrite(out.bytes.data(),1,out.bytes.size(),file.get())==out.bytes.size(),"Extra scene pack");
    printf("%s %zu bytes, %u motions, %u actors, %zu shared\n",name.c_str(),out.bytes.size(),h.motions,m.village.count,stage.bytes.size());
}
