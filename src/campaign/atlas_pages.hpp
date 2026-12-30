#pragma once
#include "catalog.hpp"
#include "packed.hpp"

namespace campaign {
extern bool fetch(unsigned offset,void* ptr,unsigned count);

// Read each group straight into its final place or via one scratch
// buffer. A sector contains the exact encoded byte count per group.
// The first 512 bytes of the workspace keep it intact during decoding.
template<class Feed>
bool readAtlasPages(const Listing& e,unsigned length,Pattern* materials,uint8_t* scratch,Feed feed){
    unsigned start=e.local+e.mesh,at=bufWidth(AtlasPages::prefix(e));
    if(e.patterns>32768||e.mobilePatterns>=e.patterns||at+AtlasPages::Directory>length||
       length>bufWidth(AtlasPages::raw(e)))return false;
    if(!fetch(start+at,scratch,AtlasPages::Directory))return false;
    at+=AtlasPages::Directory;
    auto directory=reinterpret_cast<const uint16_t*>(scratch);
    uint8_t* block=scratch+AtlasPages::Directory;
    for(unsigned i=e.mobilePatterns;i<e.patterns;){
        feed();
        unsigned n=AtlasPages::chunk(e.patterns-i);
        unsigned size=n*sizeof(Pattern),part=*directory++;
        if(!part||part>size||bufWidth(part)>length-at)return false;
        auto out=reinterpret_cast<uint8_t*>(materials+i);
        if(part==size){
            if(!fetch(start+at,out,size))return false;
        }else if(!fetch(start+at,block,bufWidth(part))||
                 !packed::decode(block,part,out,size))return false;
        i+=n;
        at+=bufWidth(part);
    }
    return at==length;
}
}

