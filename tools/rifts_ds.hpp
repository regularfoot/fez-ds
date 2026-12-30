#pragma once
#include "rift_page.hpp"
static void riftImages(const string& path,Buffer& buf,unsigned pageAt){
    RiftPage art{};
    art.magic=RiftPage::Tag;
    vector<uint32_t> raw(64*64);
    auto read=[&](const char* name){
        auto file=openFile(path+"/hole-"+name+".bin","rb");
        require(fread(raw.data(),4,raw.size(),file.get())==raw.size(),"Rift atlas");
    };
    auto texel=[&](unsigned x,unsigned y){
        return raw[(y&~7u)*64+(x&~7u)*8+spread(x)+2*spread(y)];
    };
    read("stars");
    art.palette[1]=0x8000;
    unsigned colors=2;
    for(unsigned y=0;y<64;y++)for(unsigned x=0;x<64;x++){
        auto rgb=texel(x,y)>>8;
        if(!rgb)continue;
        Pixel color=0x8000|((rgb>>19)&31)|((rgb>>6)&992)|((rgb<<7)&31744);
        unsigned id=2;
        while(id<colors&&art.palette[id]!=color)++id;
        require(id<4&&art.stars<56,"Rift stars");
        if(id==colors)art.palette[colors++]=color;
        art.points[art.stars++]=(id<<12)|(y<<6)|x;
    }
    read("rips");
    unsigned n=0;
    for(unsigned k=0;k<4;k++){
        art.begin[k]=n;
        for(unsigned y=0;y<32;y++)for(unsigned x=0;x<32;x++){
            if(!(texel(x+(k&1)*32,y+(k>>1)*32)&255))continue;
            require(n<156,"Rift edges");
            art.edge[n++]=(y<<5)|x;
        }
    }
    art.begin[4]=n;
    require(pageAt+512<=buf.size(),"Rift directory");
    memcpy(buf.data()+pageAt,&art,sizeof art);
    cout<<"Rifts "<<art.stars<<" stars "<<n<<" rip pixels"<<endl;
}
