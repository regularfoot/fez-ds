#pragma once
#include "quantum.hpp"

// The normal room mesh stops before the FQ01/FQ02 trailer in the color
// atlas. Expand its authored cells once on the host. A trile keeps its own
// shape, rotation, UVs and holes. This pass never modifies collision data.
struct QuantumArt {
    std::array<std::vector<Batch>,6> planes; // +Z, +X, -Z, -X, +Y, -Y

    std::vector<uint32_t> sky;
    void load(Painter& art,FILE* atlas){
        if(art.room.info.flags&32){
            sky.resize(512*512);
            require(packed::read(atlas,sky.data(),sky.size()*4),"Missing extra sky atlas");
        }
        if(art.room.info.location!=AreaQuantum)return;
        auto field=std::make_unique<quantum::Field>();
        require(field->read(atlas),"Invalid Quantum model data");
        for(unsigned i=0;i<field->originals;++i){
            auto& o=field->placed[i];
            field->cells[i]={o.at,uint16_t(i),o.model,uint16_t(i)};
        }
        std::vector<quantum::StreamVertex> verts(4*std::max(field->capCount,field->faceCount));
        unsigned quads[6]{};
        // Indices on disk are relative to a page. An existing partial page
        // can be filled safely since none of its original indices change.
        for(unsigned side=0;side<6;++side){
            auto& batches=planes[side];
            for(unsigned i=0;i<field->originals;++i){
                field->generated=0;
                if(side<4)field->emit(i,1u<<side,verts.data(),verts.size());
                else field->emitHorizontal(i,side==4?4096.f:-4096.f,verts.data(),verts.size());
                require(!field->clipped&&field->generated%4==0,"Quantum geometry clipped");
                for(unsigned j=0;j<field->generated;j+=4){
                    unsigned first=art.v.size()%PageSize;
                    if(first+4>PageSize){
                        art.v.resize(art.v.size()+PageSize-first);
                        first=0;
                    }
                    if(batches.empty()||first==0)
                        batches.push_back({{},{},unsigned(art.ix.size()),0,unsigned(art.v.size()/PageSize),0,0});
                    for(unsigned k=0;k<4;k++){
                        auto& v=verts[j+k];
                        art.v.push_back({v.x,v.y,v.z,v.w,v.u,v.v,255,255,255,255});
                    }
                    for(unsigned k:{0,1,2,0,2,3})art.ix.push_back(uint16_t(first+k));
                    batches.back().count+=6;
                    ++quads[side];
                }
            }
        }
        std::fprintf(stderr,"QUANTUM %u models, %u cells, %u side quads, %u top and %u bottom quads\n",
                     field->modelCount,field->originals,quads[0]+quads[1]+quads[2]+quads[3],quads[4],quads[5]);
    }
    void append(std::vector<Batch>& batches,double sn,double cs)const{
        const double normal[]={cs,sn,-cs,-sn};
        for(unsigned side=0;side<4;side++)
            if(normal[side]>.001)batches.insert(batches.end(),planes[side].begin(),planes[side].end());
    }
};
