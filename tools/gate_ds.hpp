#pragma once
#include "gate_sheet.hpp"
#include "portals.hpp"

// Convert the caller-provided 3DS atlas once, before the room workers.
// Each authored layer has constant tint and opacity. Baking those into
// its palette makes a transparent 16x16 tile cost one zero in the index.
static GateSheet gates;
static void gateImages(const string& path){
    static_assert(int(GateSheet::Count)==int(GateImageCount));
    static_assert(int(GateSheet::AboveA)==int(AboveA));
    auto file=openFile(path+"/portals.bin","rb");
    vector<uint8_t> pixels(512*512*4);
    GateAtlas src{};
    require(src.read(file.get(),pixels.data())&&src.total<=GateSheet::Cells,"Portal atlas");
    gates.magic=GateSheet::Magic;
    unsigned skipped=0,total=0;
    for(unsigned i=0;i<GateImageCount;i++){
        const auto& layer=src.layers[i];
        require(!(layer.w&(layer.w-1))&&!(layer.h&(layer.h-1)),"Portal repeat dimensions");
        auto& dst=gates.layer[i];
        dst={layer.w,layer.h,uint16_t(layer.first),uint16_t(layer.columns())};
        float opacity=1;
        unsigned tint[3]={255,255,255};
        if(i==IndustryB)opacity=.5f;
        else if(i==IndustryF)opacity=.325f;
        else if((i>=WaterfrontC&&i<=WaterfrontA)||(i>=AboveC&&i<=AboveA)){
            bool zu=i>=AboveC;
            unsigned n=i-(zu?AboveC:WaterfrontC);
            float a[]={.7f,.5f,.4f},b[]={.7f,.6f,.5f};
            float start[]={zu?35/51.f:1.f,1,zu?.97647f:1.f};
            float end[]={zu?11/85.f:.1215686f,zu?.4f:.96f,1};
            for(int j=0;j<3;j++)
                tint[j]=unsigned(255*(start[j]+(end[j]-start[j])*(zu?b[n]:a[n]))+.5f);
            opacity=n==2?1.f:.3f+.2f*n+(zu?.1f:0.f);
        }
        auto channel=[&](unsigned c,int j){return (c*tint[j]+127)/255>>3;};
        unsigned entries=layer.columns()*(layer.h/16);
        uint16_t seen[1024]{};
        for(unsigned j=0;j<entries;j++){
            unsigned cell=layer.first+j,id=src.tiles[cell];
            ++total;
            require(id<src.unique&&id<1024,"Portal reference");
            if(seen[id]){gates.refs[cell]=seen[id];continue;}
            GateSheet::Tile next{};
            unsigned used=0;bool any=false;
            for(unsigned k=0;k<256;k++){
                unsigned u=16*(id%32)+(k&15),v=16*(id/32)+(k>>4);
                unsigned pos=(v&~7u)*512+(u&~7u)*8+spread(u)+2*spread(v);
                auto p=pixels.data()+4*pos;
                unsigned alpha=unsigned(p[0]*opacity*32/255+.5f);
                any|=bool(p[0]);
                unsigned ink=channel(p[3],0)|(channel(p[2],1)<<5)|(channel(p[1],2)<<10);
                unsigned value=(ink|0x8000)|(alpha<<16);
                if(!alpha&&i!=GraveRain)value=0;
                unsigned n=0;while(n<used&&next.colors[n]!=value)++n;
                if(n==used){
                    require(used<32,"Portal tile palette");
                    next.colors[used++]=value;
                }
                next.sample[k]=uint8_t(n);
            }
            if(!any){++skipped;continue;}
            require(gates.used<GateSheet::Limit,"Portal tiles");
            gates.tile[gates.used++]=next;
            gates.refs[cell]=seen[id]=uint16_t(gates.used);
        }
    }
    cout<<"Portals "<<GateImageCount<<" layers, "<<gates.used<<" tiles, "
        <<skipped<<"/"<<total<<" empty cells, "<<bufWidth(sizeof gates)<<" bytes per hub"<<endl;
}
