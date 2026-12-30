#pragma once
// The door is painted on the rock four blocks behind the curtain. Copy
// the adjacent rock texels the same way as sealCascade() in the 3DS port.
// Give the patch its own object so both renderers remove it on the code.
static Batch closedWaterfall(Painter& art){
    const auto& r=art.room;
    if(!r.cascade.data)return {};
    int entrance=r.entrance(7);
    require(entrance>=0,"Missing cascade door");
    auto& d=r.doors[entrance];
    int x=lround(-64*d.center()),y=lround(64*d.bottom),z=lround(64*(1-d.depth));
    for(unsigned i=0;i<r.info.batches;i++){
        auto& b=r.batches[i];
        if(!(b.mask&0x100))continue;
        for(unsigned j=b.start;j<b.start+b.count&&j<r.quadIndices;j+=6){
            auto a=art.v.at(j/6*4),c=art.v.at(j/6*4+2);
            if(d.side!=2||a.z!=z||c.z!=z||a.x<x+256||c.x>x-64||a.y>y||c.y<y+256)continue;
            unsigned first=art.v.size()%PageSize;
            if(first+4>PageSize){art.v.resize(art.v.size()+PageSize-first);first=0;}
            Batch batch{{},{},unsigned(art.ix.size()),6,unsigned(art.v.size()/PageSize),b.mask,ClosedCascade};
            for(unsigned k=0;k<4;k++){
                Vertex p=a;
                p.x=x+(k==1||k==2?-64:64);p.y=y+(k>=2?256:0);p.z=z-1;
                p.u=a.u+lround(double(p.x+192-a.x)*(c.u-a.u)/(c.x-a.x));
                p.v=a.v+lround(double(p.y-a.y)*(c.v-a.v)/(c.y-a.y));
                art.v.push_back(p);
            }
            for(unsigned k:{0,1,2,0,2,3})art.ix.push_back(uint16_t(first+k));
            return batch;
        }
    }
    require(false,"Missing waterfall rock face");
    return {};
}

