#pragma once
#include "panel.hpp"

static vector<uint32_t> stationery(const Panel& panel,const Story& story){
    // Sample the supplied letter renderer at each ink reveal.
    // Each paper texel keeps its own reveal time in the final byte.
    vector<uint32_t> pixels(512*256);
    vector<uint32_t> sheet(162*192);
    for(unsigned k=0;k<160;k++){
        panel.bubble(pixels.data(),story.pages[story.find(Letter)],k,true);
        for(int y=0;y<192;y++)for(int x=0;x<162;x++){
            auto c=pixels[Canvas::offset(x,y)];
            auto& ink=sheet[y*162+x];
            auto color=(c&255)?rgb(c>>24,(c>>16)&255,(c>>8)&255):0;
            if(!k)ink=color;
            else if(color!=int(ink&65535)&&!(ink>>16))ink|=k<<16;
        }
    }
    return sheet;
}
