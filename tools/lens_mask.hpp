#pragma once
// The 3DS side views omit some faces of the original triles. Compare
// their vertical rectangles with the unflattened stationary mesh, then
// keep only fragments visible through gaps in the packed silhouette.
// The Python side samples lighting and materials only for these texels.
static void maskWalls(const Room& r,Facets& grid,int front,int back){
    using Key=Facets::LocationKey;
    using Mask=array<uint16_t,16>;
    struct Rect {int16_t x0,y0,x1,y1,z,side;};
    static_assert(sizeof(Rect)==12);
    map<Key,Mask> walls;
    Rect w;
    while(size_t bytes=fread(&w,1,sizeof w,stdin)){
        require(bytes==sizeof w&&unsigned(w.side)<4,"Wall rectangle");
        int d=(w.side&1)?0:2,a=(d+1)%3,b=(d+2)%3;
        auto p=Room::unproject(w.side,w.x0,w.y0,w.z);
        auto q=Room::unproject(w.side,w.x1,w.y1,w.z);
        int lo[]={int(p.x),int(p.y),int(p.z)},hi[]={int(q.x),int(q.y),int(q.z)};
        if(lo[a]>hi[a])swap(lo[a],hi[a]);
        if(lo[b]>hi[b])swap(lo[b],hi[b]);
        for(int x=lo[a]>>4;x*16<hi[a];++x){
            unsigned bits=(1u<<min(16,hi[a]-x*16))-(1u<<max(0,lo[a]-x*16));
            for(int y=lo[b]>>4;y*16<hi[b];++y){
                auto& mask=walls[{w.side<2?front:back,d,lo[d],x,y}];
                for(int j=max(0,lo[b]-16*y);j<min(16,hi[b]-16*y);++j)mask[j]|=bits;
            }
        }
    }
    require(!ferror(stdin),"Wall input");
    decltype(grid.faces) missing;
    for(auto& [key,mask]:walls){
        auto [tag,d,z,x,y]=key;
        for(int which:{0,tag}){
            auto it=grid.faces.find({which,d,z,x,y});
            if(it==grid.faces.end())continue;
            for(unsigned k=0;k<256;++k)if(it->second[k])mask[k>>4]&=~(1u<<(k&15));
        }
        for(unsigned j=0;j<16;++j)if(mask[j]){
            auto& patch=missing[key];
            for(int i=0;i<16;++i)patch[j*16+i]=(mask[j]>>i)&1;
        }
    }
    grid.flatten(r.info.location);
    exposedTiles<224>(r,missing,grid.faces,[](const auto&){return true;},[&](const auto& q){
        auto [tag,d,z,x,y]=q.first;
        int16_t header[]={int16_t(tag==front?1:-1),int16_t(d),int16_t(z),int16_t(x),int16_t(y)};
        auto& mask=walls.at(q.first);
        require(fwrite(header,sizeof header,1,stdout)==1&&
                fwrite(mask.data(),sizeof mask,1,stdout)==1,"Mask output");
    });
}
