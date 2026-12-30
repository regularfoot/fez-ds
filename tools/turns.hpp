#pragma once
#include "arc_data.hpp"
// Bake the actual intervening cameras, not blends of two different sides.
// Each page uses the existing renderer and its indexed, depth-tested tiles.
static void makeTurns(const string& dir,const string& worldFile,const string& dest){
    auto resident=make_unique<Pack>();
    auto input=openFile(worldFile,"rb");
    require(fread(resident.get(),sizeof(Pack),1,input.get())==1&&
            resident->info.location==World,"Turn source");
    arc::Directory book{};
    book.signature=arc::Signature;
    for(int i=0;i<27;i++){
        book.outer[i]=lround(cameraPhase(i,false)*2*Steps);
        book.inner[i]=lround(cameraPhase(i,false)*2*InsideSteps);
    }
    for(int i=0;i<40;i++)book.crossing[i]=lround(cameraPhase(i,true)*2*InsideSteps);
    vector<vector<uint8_t>> pieces(arc::Count);
    unsigned peak=0;
    auto put=[&](Pack& p,Archive& out,double a,int id,int band){
        constexpr int slot=arc::Slot;
        arc::Slice slice{};
        slice.axis={int(round(4096*cos(a))),int(round(4096*sin(a)))};
        slice.tiles=p.tiles;slice.index=p.index;slice.colors=p.colors;slice.rough=p.rough;
        slice.gate=p.gateOpen[slot];slice.interior=p.rooms[0].views[slot];
        slice.lid=p.lidOpen[(slice.interior.w?Angles:0)+slot];
        for(int i=0;i<4;i++)slice.lift[i]=p.lifts[i][slot];
        for(int i=0;i<Homes;i++)slice.doors[i]=p.doorsOpen[slot][i];
        for(int i=0;i<arc::Span&&i+band*arc::Stride<Rows;i++)
            slice.strips[i]=p.strips[slot][i+band*arc::Stride];
        auto& payload=pieces.at(id);
        require(payload.empty(),"Duplicate turn page");
        payload.assign(out.bytes.begin()+sizeof p,out.bytes.end());
        memcpy(payload.data(),&slice,sizeof slice);
        payload.resize(arc::sectors(payload.size()));
        peak=max(peak,unsigned(payload.size()));
        require(payload.size()+sizeof p<=arc::Page,"Turn page too large");
    };
    string house[Homes];
    for(string name:{"world","tower"}){
        bool tower=name=="tower";
        auto mesh=openFile(dir+"/"+name+".bin","rb"),tex=openFile(dir+"/"+name+"-atlas.bin","rb");
        Room r;
        require(r.read(mesh.get())&&r.info.location==(tower?Tower:World),"Turn location");
        if(!tower)for(int j=0;j<Homes;j++)house[j]=sceneFiles[r.doors[j].target];
        Terrain g(r,mesh.get(),tex.get());
        for(int view=0;view<Angles;view++){
            Archive page;Pack p{};page.bytes.resize(sizeof(Pack)+sizeof(arc::Slice));
            constexpr int slot=arc::Slot;
            g.render(view,-1,-1,.5);
            auto image=g.canvas;auto depth=g.depth;
            if(tower){
                for(unsigned j=0;j<r.info.motions;j++)liftFrame(p,page,g,view,j,.5,slot);
            }else{
                auto closed=g.canvas;
                g.render(view,Homes+1,-1,.5);
                change(page,p.gateOpen[slot],g,closed,W/2,Top*Unit);
                for(int j=0;j<=Homes;j++){
                    if(unsigned(j)==resident->home)continue;
                    if(j<Homes){
                        unsigned face=r.doors[j].side,side=view/Steps;
                        if(face!=side&&face!=((side+1)&3))continue;
                    }
                    g.render(view,j,-1,.5);
                    change(page,j==Homes?p.lidOpen[slot]:p.doorsOpen[slot][j],g,closed,W/2,Top*Unit);
                }
            }
            g.canvas.swap(image);g.depth.swap(depth);
            for(int j=0;j<arc::Bands;j++){
                Archive out=page;Pack frame=p;
                Atlas tiles;tiles.store({});
                int row=j*arc::Stride;
                tiles.add(frame,g,slot,row*8,min(H,(row+arc::Span)*8));tiles.finish(out,frame);
                put(frame,out,(view+.5)*(M_PI/2)/Steps,arc::pageNumber(true,tower,-1,view*2,j),j);
            }
        }
    }
    for(int h=0;h<Homes;h++){
        string path=dir+"/"+house[h];
        auto mesh=openFile(path+".bin","rb"),tex=openFile(path+"-atlas.bin","rb");
        Room r;
        const auto& home=resident->rooms[h];
        require(r.read(mesh.get())&&r.info.location==home.info.location,"Turn interior");
        Painter g(r,mesh.get(),tex.get(),512,384);
        for(int view=0;view<Poses;view++){
            Archive page;Pack p{};page.bytes.resize(sizeof(Pack)+sizeof(arc::Slice));
            interiorFrame(g,view,p.rooms[0].views[arc::Slot],page,home.data.bytes,
                          p.lidOpen[Angles+arc::Slot],.5);
            put(p,page,(view+.5)*(M_PI/2)/InsideSteps,arc::pageNumber(false,false,h,view*2,0),0);
        }
    }
    Archive bank;bank.bytes.resize(arc::Header);
    for(unsigned i=0;i<arc::Count;i++){
        auto& data=pieces[i];
        require(!data.empty(),"Missing turn page");
        book.sector[i]=bank.bytes.size()/512;
        bank.add(data);
    }
    require(bank.bytes.size()/512<65536,"Turn directory overflow");
    book.sector[arc::Count]=bank.bytes.size()/512;
    memcpy(bank.bytes.data(),&book,sizeof book);
    auto output=openFile(dest,"wb");
    require(fwrite(bank.bytes.data(),bank.bytes.size(),1,output.get())==1,"Writing turn bank");
    printf("Turn bank: %u pages, %zu bytes, peak %u\n",arc::Count,bank.bytes.size(),peak);
}
