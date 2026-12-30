#pragma once
#include "catalog.hpp"
namespace campaign {
extern bool fetch(unsigned offset,void* ptr,unsigned count);

// On a long diagonal in the observatory the complete atlas no longer
// fits beside the unmerged faces. Keep the original material numbers,
// but read only the tiles that survive visibility testing. The live
// ray caster needs their alpha masks before it chooses nearer surfaces.
struct PartialAtlas {
    const Pattern* data=nullptr;
    const uint16_t* offset=nullptr;
    unsigned size=0;
    const Pattern* get(const Pattern* full,unsigned id)const{
        if(full)return full+id;
        return data&&offset[id]!=65535?data+offset[id]:nullptr;
    }
    static constexpr unsigned Run=256,Bytes=Run*sizeof(Pattern);
    template<class Feed>
    bool load(Face* faces,unsigned count,unsigned n,unsigned bytes,unsigned start,void* scratch,Feed feed){
        *this={};
        unsigned head=count*sizeof(Face);
        unsigned size=(n+1u)&~1u;
        if(!n||head+size*sizeof(uint16_t)>bytes)return true;
        auto map=reinterpret_cast<uint16_t*>(faces+count);
        memset(map,255,n*sizeof(uint16_t));
        unsigned needed=0;
        for(unsigned j=0;j<count;++j){
            unsigned id=faces[j].texture;
            if(id>=n)return false;
            if(map[id]==65535){map[id]=0;++needed;}
        }
        if(!needed||head+size*sizeof(uint16_t)+needed*sizeof(Pattern)>bytes)return true;
        auto dst=reinterpret_cast<Pattern*>(map+size);
        auto part=static_cast<Pattern*>(scratch);
        unsigned next=0;
        for(unsigned j=0;j<n;){
            while(j<n&&map[j]==65535)++j;
            if(j==n)break;
            unsigned end=n-j>Run?j+Run:n;
            while(map[end-1]==65535)--end;
            feed();
            if(!fetch(start+j*sizeof(Pattern),part,(end-j)*sizeof(Pattern)))return false;
            for(unsigned k=j;k<end;++k)if(map[k]!=65535){
                map[k]=next;
                dst[next++]=part[k-j];
            }
            j=end;
        }
        if(next!=needed)return false;
        data=dst;offset=map;this->size=needed;
        return true;
    }
};
}

