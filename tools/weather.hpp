#pragma once
#include "cloud_field.hpp"

static void weather(Pack& p,Archive& out,const Painter& g,const string& dir){
    auto& w=p.weather;
    const auto& r=g.room;
    unsigned sky=r.info.location==Village?2:0;require(r.sprites[sky].type==Sky&&r.sprites[sky+1].type==Stars,"Village sky layout");
    auto f=r.frame(r.sprites[sky].idle,0);
    require(f.w==24&&f.h==8,"Village gradient changed");
    for(int y=0;y<8;y++)for(int x=0;x<24;x++)w.color[x][y]=g.texel(f.x+x,f.y+y)>>8;
    auto file=openFile(dir+"/stars.bin","rb");
    vector<uint32_t> raw(512*256);
    require(fread(raw.data(),4,raw.size(),file.get())==raw.size(),"Missing star map");
    vector<Star> stars;
    for(int y=0;y<256;y++)for(int x=0;x<512;x++){
        auto pixel=raw[(y&~7)*512+(x&~7)*8+spread(x)+2*spread(y)]>>8;
        if(!pixel)continue;
        int bright=(pixel>>16)>128;
        w.starColor[bright]=pixel;
        stars.push_back({uint16_t(x),uint8_t(y),uint8_t(bright)});
    }
    w.stars=out.add(stars);w.count=stars.size();
    require(w.count&&w.starColor[0]&&w.starColor[1],"Empty star map");
    unsigned first=sky+2;
    auto mask=r.sprites[first];
    CloudField field;
    field.start(first,8,mask.speed,mask.dz,mask.dx==0,r.info.location);
    for(unsigned i=0;i<64;i++){
        auto& a=field.items[i];
        w.clouds[i]={int16_t(round(atan2(a.sinPhi,a.cosPhi)*32768/M_PI)),
                     int16_t(round(a.localY*16)),a.mask,a.layer};
    }
    size_t before=out.bytes.size();
    for(unsigned i=0;i<8;i++){
        auto s=r.sprites[first+i];auto frame=r.frame(s.idle,0);
        require(s.type==Cloud&&frame.w==frame.h&&frame.w<=256,"Village cloud frame");
        vector<Streak> spans;
        int n=frame.w;
        for(int y=0;y<n;y++){
            auto alpha=[&](int x){
                unsigned a=g.texel(frame.x+x,frame.y+y)&255;
                return (a*5+127)/255;
            };
            for(int x=0;x<n;){
                unsigned a=alpha(x);int start=x++;
                while(x<n&&alpha(x)==a)x++;
                if(a)spans.push_back({uint8_t(y),uint8_t(start),uint8_t(x-1),uint8_t(a)});
            }
        }
        require(!spans.empty()&&spans.size()<65536,"Missing cloud coverage");
        w.mask[i]={out.add(spans),uint16_t(spans.size()),uint16_t(n)};
    }
    printf("sky %u stars, %zu mask bytes, %g by %g\n",w.count,out.bytes.size()-before,r.info.width,r.info.depth);
}
