#pragma once
#include "facets.hpp"
#include "horizontal.hpp"
#include "sight.hpp"
#include "atlas_pages.hpp"
#include "lens_mask.hpp"

// Additional stationary wall fragments that the four side-view meshes
// do not contain. Existing art, signed faces and moving doors win.
static void fillWalls(Facets& grid,unsigned room,int front,int back){
    if(lensFile.empty())return;
    auto input=openFile(lensFile,"rb");
    char magic[4];
    uint32_t offsets[LocationCount+1];
    constexpr unsigned size=sizeof(Facets::Patch)+5*sizeof(int16_t);
    require(fread(magic,4,1,input.get())==1&&!memcmp(magic,"LDS1",4)&&
            fread(offsets,sizeof offsets,1,input.get())==1,"Glasses directory");
    unsigned start=offsets[room],end=offsets[room+1];
    require(start<=end&&!(start%size)&&!(end%size)&&
            !fseek(input.get(),sizeof magic+sizeof offsets+start,SEEK_SET),"Glasses range");
    for(unsigned at=start;at<end;at+=size){
        int16_t key[5];Facets::Patch patch;
        require(fread(key,sizeof key,1,input.get())==1&&
                fread(&patch,sizeof patch,1,input.get())==1&&
                abs(key[0])==1&&(key[1]==0||key[1]==2),"Glasses tile");
        auto& tile=grid.faces[{key[0]<0?back:front,key[1],key[2],key[3],key[4]}];
        for(unsigned k=0;k<patch.size();++k)if(!tile[k])tile[k]=patch[k];
    }
}

// Encode a rectangle only at its lowest (u,v) cell. The 12 upper
// bits are unused for static faces, and are stripped during loading.
static void joinSolid(std::vector<Face>& faces,const std::vector<Pattern>& textures){
    std::vector<bool> solid(textures.size(),true);
    for(unsigned j=0;j<textures.size();++j)
        for(unsigned b:textures[j].indices)if(!(b&15)||!(b>>4)){solid[j]=false;break;}
    using Key=std::tuple<int,int,int,int>;
    std::map<Key,unsigned> cells;
    for(unsigned j=0;j<faces.size();++j){
        auto& f=faces[j];
        if((f.object&&f.object!=ClosedCascade)||!solid[f.texture])continue;
        int a=f.axis&3;
        cells[{f.axis,f.center[a],f.center[(a+1)%3],f.center[(a+2)%3]}]=j;
    }
    while(!cells.empty()){
        auto [key,j]=*cells.begin();
        auto [axis,d,u,v]=key;
        int w=1,h=1;
        while(w<63&&cells.count({axis,d,u+16*w,v}))++w;
        while(h<63){
            int x=0;
            while(x<w&&cells.count({axis,d,u+16*x,v+16*h}))++x;
            if(x<w)break;
            ++h;
        }
        for(int x=0;x<w;x++)for(int y=0;y<h;y++)cells.erase({axis,d,u+16*x,v+16*y});
        faces[j].axis|=(w<<4)|(h<<10);
    }
}



// A separate surface set retains the horizontal and forward-facing detail
// that is deliberately absent from the side-view collision projections.
static void perspective(const SceneArt& art,Listing& l,Buffer& buf,mutex& decoder,bool masks=false){
    Facets grid;
    auto& r=art.room;auto& h=r.info;
    grid.outside=r.outside();
    // Keep oppositely facing detail in separate layers. Merging them
    // exposed the back of murals and the underside of grass in glasses.
    constexpr int Front=65536,Back=65537;
    auto owner=[&](unsigned tag){
        if(tag>=Recess&&tag<HeartMesh)return 0;
        return int(tag);
    };
    auto draw=[&](unsigned first,unsigned count,unsigned page){
        auto at=[&](unsigned j)->const Vertex&{return art.v.at(page*PageSize+art.ix.at(j));};
        for(unsigned j=first;j<first+count;j+=3)
            grid.triangle(at(j),at(j+1),at(j+2),h.atlas,art.tex);
    };
    for(unsigned i=0;i<h.batches;i++){
        auto b=r.batches[i];
        if(!b.mask||(b.object>=GoldMesh&&b.object<Lid))continue;
        grid.layer=(b.mask&0x100)&&b.object<=h.portals?0:owner(b.object);
        if(!grid.layer&&(b.mask&0x100)&&(b.mask&15))
            grid.layer=b.mask&3?Front:Back;
        draw(b.start,b.count,b.page);
    }
    if(art.cascadeWall.count){
        grid.layer=ClosedCascade;
        draw(art.cascadeWall.start,art.cascadeWall.count,art.cascadeWall.page);
    }
    for(unsigned i=0;i<h.walls;++i){
        grid.layer=art.frontWall(i)?Front:Back;
        draw(h.indices+6*i,6,0);
    }
    grid.layer=0;
    auto file=openFile(dir+"/perspective.bin","rb");
    horizontal::Entry e{};
    require(horizontal::locate(file.get(),h.location,e),"horizontal index");
    if(e.offset){
        auto data=make_unique<horizontal::Data>();
        horizontal::Header hd{};
        vector<Vertex> vv(horizontal::MaxQuads*4);
        vector<uint32_t> tex(512*512);
        unique_lock<mutex> lock(decoder);
        require(horizontal::read(file.get(),e,hd,*data,vv.data(),tex.data(),r.bodyCount),"horizontal data");
        lock.unlock();
        for(unsigned i=0;i<hd.models;i++){
            auto& m=data->models[i];
            for(unsigned k=m.first;k<m.first+m.count;k++){
                auto& p=data->placements[k];
                grid.layer=owner(p.owner);
                if(!grid.layer)grid.layer=m.up?Front:Back;
                for(unsigned q=m.start;q<m.start+m.quads;q++){
                    Vertex z[4];
                    for(int j=0;j<4;j++){
                        auto& v=z[j];v=vv[q*4+j];v.x+=p.x;v.y+=p.y;v.z+=p.z;
                        v.r=p.color[0];v.g=p.color[1];v.b=p.color[2];
                    }
                    grid.triangle(z[0],z[1],z[2],512,tex);
                    grid.triangle(z[0],z[2],z[3],512,tex);
                }
            }
        }
    }
    if(masks)return maskWalls(r,grid,Front,Back);
    grid.flatten(h.location,&r);
    fillWalls(grid,h.location,Front,Back);
    // Add the horizontal faces after flattening. Partial top tiles must not
    // be merged with other depths, including the underside of a neighbour.
    for(unsigned side=0;side<6;side++){
        grid.layer=(side<2||side==4)?Front:Back;
        for(auto& batch:art.quantum.planes[side])draw(batch.start,batch.count,batch.page);
    }
    grid.coat(Front,Back);
    // drawFinds uses meshes at the end of the source buffer. Rasterize
    // their individual surfaces at native trixel resolution. The extra
    // half-block offset fits each local face into a single 16x16 patch.
    require(h.items<=FindCount,"Item transforms");
    for(unsigned i=0;i<h.items;++i){
        auto& item=r.items[i];
        if(!item.looseGold()&&item.kind!=AntiCube&&item.kind!=SmallKey)continue;
        unsigned model=item.kind==GoldBit?GoldMesh:item.kind==WholeCube?CubeMesh:
                       item.kind==AntiCube?AntiMesh:KeyMesh;
        for(unsigned j=h.batches;j>0;--j){
            auto& part=r.batches[j-1];
            if(part.mask||part.object<GoldMesh)break;
            if(part.object!=model)continue;
            grid.layer=FindBegin+i;
            auto vertex=[&](unsigned k){
                auto v=art.v.at(part.page*PageSize+art.ix.at(k));
                v.x+=32;v.y+=32;v.z+=32;
                // Gold carries additive highlight strength in RGB.
                // Sample its base texture without multiplying by it.
                if(model==GoldMesh)v.r=v.g=v.b=255;
                return v;
            };
            for(unsigned k=part.start;k<part.start+part.count;k+=3)
                grid.triangle(vertex(k),vertex(k+1),vertex(k+2),h.atlas,art.tex);
            break;
        }
    }
    vector<Face> faces;vector<Pattern> textures;
    map<Facets::Patch,unsigned> dictionary;
    unsigned doorTiles=0;
    auto encode=[&](const Facets::Patch& patch){
        auto& t=textures.emplace_back();
        auto pal=Facets::colors(patch);
        copy(pal.begin(),pal.end(),t.palette);
        for(unsigned i=0;i<128;i++)
            t.indices[i]=Facets::nearest(patch[2*i],pal)|(Facets::nearest(patch[2*i+1],pal)<<4);
    };
    // Both renderers use one mesh. Put rotating pieces and their unique
    // materials first so the side view can read just those two prefixes.
    for(unsigned pass=0;pass<2;pass++){
      for(auto& [key,patch]:grid.faces){
        auto [tag,axis,d,x,y]=key;
        if((tag<Front&&articulated(tag))!=(pass==0))continue;
        if(tag==ClosedCascade)continue;
        Face f{};
        f.center[axis]=d;f.center[(axis+1)%3]=16*x+8;f.center[(axis+2)%3]=16*y+8;
        f.axis=axis|(tag==Front?4:tag==Back?8:0);
        f.object=tag>=Front?0:tag;
        if(f.object>=FindBegin){
            require(f.object<FindEnd,"Item index");
            for(auto& coord:f.center)coord-=8;
        }
        // The stone and door collapse to the same depth in DS units.
        // Pair their textures on a single face: no z-fighting and no
        // change to the face budget or the coverage of the wall.
        auto cover=art.cascadeWall.count&&tag==Back?
            grid.faces.find({ClosedCascade,axis,d,x,y}):grid.faces.end();
        if(cover!=grid.faces.end()){
            for(unsigned k=0;k<256;k++)require(patch[k]&&cover->second[k],"Incomplete waterfall seal");
            f.texture=textures.size();f.object=ClosedCascade;
            encode(patch);encode(cover->second);++doorTiles;
        }else{
            auto [it,add]=dictionary.emplace(patch,textures.size());
            if(add)encode(patch);
            f.texture=it->second;
        }
        faces.push_back(f);
      }
      if(!pass){
          require(faces.size()<49152&&textures.size()<49152,"motion limits");
          l.mobileFaces=faces.size();l.mobilePatterns=textures.size();
          unsigned need=l.size+bufWidth(faces.size()*sizeof(Face))+bufWidth(textures.size()*sizeof(Pattern));
          for(auto& sheet:l.view)
              require(need+bufWidth(sheet.count*sizeof(Stamp))<=Reserve,"motion buffers too large");
      }
    }
    require(!art.cascadeWall.count||doorTiles==8,"Waterfall door mask");
    require(lensFits(faces.size(),textures.size()),("perspective limits "+to_string(faces.size())+" "+to_string(textures.size())).c_str());
    if(faces.size()>1450)joinSolid(faces,textures);
    l.mesh=buf.pad(512);l.faces=faces.size();l.patterns=textures.size();
    buf.put(faces.data(),faces.size());
    storeAtlas(l,buf,textures);
    vantage::tables(r,faces,textures,buf);
}
