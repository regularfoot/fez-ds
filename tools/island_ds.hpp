#pragma once
#include "vistas.hpp"
#include "island.hpp"

// Preserve the original texel grid. A texel is 1/32 of a world unit
// in the source room and 1/8 of a unit in the receiving room.
static void islandView(const Room& room,Buffer& buf,const Listing& l){
    unsigned count=0;
    for(unsigned i=0;i<room.info.portals;++i)count+=room.doors[i].far();
    if(!count)return;
    const unsigned id=room.info.location;
    auto fp=openFile(dir+"/vistas.bin","rb");
    distant::Index index;
    distant::Page page;
    vector<Vertex> geometry(distant::Page::Capacity);
    vector<Pixel> tex(distant::Page::Bytes/2);
    require(index.read(fp.get()) && index.has(id) &&
            index.load(fp.get(),id,page,geometry.data(),tex.data()),"Faraway panorama");
    require(page.count==count && buf.size()==l.size,"Faraway sides");
    for(unsigned i=0;i<room.info.portals;++i){
        auto& d=room.doors[i];
        if(!d.far())continue;
        auto* face=page.forSide(d.side);
        require(face&&face->waterLocked()==d.waterLocked(),"Faraway portal");
    }
    Buffer image;
    IslandPage header{};
    header.count=count;
    image.resize(sizeof(header)+(page.vertices/6)*sizeof(IslandStrip));
    vector<IslandStrip> strips;
    unsigned first=0,used=0;
    for(unsigned i=0;i<count;++i){
        auto& face=header.face[i]=page.faces[i];
        face.end/=6;
        for(;first<face.end;++first){
            auto& a=geometry[first*6];
            auto& b=geometry[first*6+5];
            auto across=[&](const Vertex& v){
                return int(Room::across(face.side,{float(v.x),float(v.y),float(v.z)}));
            };
            int w=(b.u-a.u)/32,h=(b.v-a.v)/32;
            int u=a.u/32,v=a.v/32;
            require(u>=0&&v>=0&&w>0&&h>0&&((u|v|w|h)&7)==0&&u+w<=512&&v+h<=512&&
                    across(b)-across(a)==2*w&&a.y-b.y==2*h&&
                    !(across(a)&1)&&!(a.y&1),"Faraway quad");
            IslandStrip s{int16_t(across(a)/2),int16_t(-a.y/2),uint16_t(w),uint16_t(h),unsigned(image.size())};
            strips.push_back(s);
            vector<Pixel> decoded(w*h);
            for(int y=0;y<h;y++)for(int x=0;x<w;x++){
                int tx=x+u,ty=y+v;
                unsigned n=(ty&~7)*512+(tx&~7)*8+spread(tx)+2*spread(ty);
                require(2*n<page.bytes,"Faraway page overflow");
                unsigned c=tex[n];
                // The GPU tests alpha > 0 on both RGBA5551 and RGBA4 pages.
                if(page.alpha){
                    if(c&15)decoded[y*w+x]=rgb((c>>12)*17,((c>>8)&15)*17,((c>>4)&15)*17);
                }else if(c&1)decoded[y*w+x]=0x8000|(c>>11)|((c>>1)&992)|((c&62)<<9);
            }
            used+=decoded.size()*2;
            image.put(decoded.data(),decoded.size());
        }
    }
    require(used==page.bytes&&strips.size()*6==page.vertices,"Faraway area");
    memcpy(image.data(),&header,sizeof(header));
    memcpy(image.data()+sizeof(header),strips.data(),strips.size()*sizeof(IslandStrip));
    vector<uint8_t> compressed(LZ4_compressBound(int(image.size())));
    int bytes=LZ4_compress_default((const char*)image.data(),(char*)compressed.data(),int(image.size()),int(compressed.size()));
    require(bytes>0,"Packing distant landscape");
    IslandBlock size{unsigned(image.size()),unsigned(bytes)};
    buf.put(&size);buf.put(compressed.data(),bytes);buf.pad(512);
    reinterpret_cast<Local*>(buf.data())->flags|=Local::Islands;
}
static void islandBudget(const Listing& l,const Buffer& buf){
    if(!(reinterpret_cast<const Local*>(buf.data())->flags&Local::Islands))return;
    auto& block=*reinterpret_cast<const IslandBlock*>(buf.data()+l.size);
    unsigned peak=0;
    for(auto& pane:l.view)peak=max(peak,pane.bytes);
    unsigned mobile=bufWidth(l.mobileFaces*sizeof(campaign::Face))+bufWidth(l.mobilePatterns*sizeof(Pattern));
    require(l.view[0].start+bufWidth(block.raw)+peak+mobile+128*1024<Reserve,"Faraway view budget");
}

