#pragma once
// The FV01 importer and the generated simulation share the original
// distant::Face. Each island is a sparse set of 1/32-trile rectangles.
namespace campaign {
static constexpr unsigned IslandPack=0x31564446; // FDV1
struct IslandStrip {
    int16_t x,y;
    uint16_t w,h;
    uint32_t texels;
};
struct IslandPage {
    unsigned count;
    fez::distant::Face face[4];
    const IslandStrip* strips()const{return reinterpret_cast<const IslandStrip*>(this+1);}
    const fez::distant::Face* forSide(unsigned side)const{
        for(unsigned j=0;j<count;++j)if(face[j].side==side)return face+j;
        return nullptr;
    }
};
struct IslandBlock {
    unsigned raw,packed;
};
static_assert(sizeof(IslandPage)==132 && sizeof(IslandStrip)==12);
}

