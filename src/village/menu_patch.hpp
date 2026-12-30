#pragma once
#include <stdint.h>
namespace village {
// Keep the current BG3 page and the text on it during navigation. Build
// the list without writing to the LCD. The short commit starts at VBlank.
struct MenuPatch {
    struct Line {uint8_t y,first,last;};
    Line rows[2*192];
    unsigned count;
    bool plan(const volatile uint16_t* visible,const uint16_t* next){
        count=0;
        unsigned total=0;
        for(unsigned y=0;y<192;++y,next+=256,visible+=256){
            unsigned x=0;
            while(x<256){
                while(x<256&&visible[x]==next[x])++x;
                if(x==256)break;
                unsigned begin=x++;
                while(x<256&&visible[x]!=next[x])++x;
                // Keep both sides of the cursor separate. The label in
                // between is unchanged even on a full-width slot row.
                total+=x-begin;
                if(total>4096||count>=sizeof rows/sizeof *rows)return false;
                rows[count++]={uint8_t(y),uint8_t(begin),uint8_t(x-1)};
            }
        }
        return true;
    }
    void commit(volatile uint16_t* visible,const uint16_t* next)const{
        for(unsigned i=0;i<count;++i){
            auto line=rows[i];
            unsigned row=unsigned(line.y)*256;
            for(unsigned x=line.first;x<=line.last;++x)visible[row+x]=next[row+x];
        }
    }
};
}
