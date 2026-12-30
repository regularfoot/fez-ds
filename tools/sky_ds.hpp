#pragma once
// The donor atlas stores three independently scrolling layers in most
// outdoor rooms. Divide them into 8x8 tiles. Keep the original RGBA palette,
// exact transparent pixels and the larger world period of reduced textures.
struct SkyBuilder {
    SkyPlanes header{};
    Buffer data;
    SkyBuilder(){
        data.resize(256);
        std::fill_n(header.tint,24,0xffffffu);
    }
    template<class Read>
    void layer(const Sprite& s,const Frame& f,Read sample){
        require(s.id==header.count&&s.id<8&&f.w&&f.h&&!(f.w&7)&&!(f.h&7),
                "sky layer order or dimensions");
        SkyChunk& layer=header.layer[header.count++];
        layer.width=f.w;layer.height=f.h;
        vector<uint32_t> palette{0};
        map<uint32_t,uint8_t> colors{{0,0}};
        vector<array<uint8_t,64>> blocks;
        for(int y=0;y<f.h;y+=8)for(int x=0;x<f.w;x+=8){
            auto& block=blocks.emplace_back();
            for(int j=0;j<64;j++){
                unsigned c=sample(f.x+x+(j&7),f.y+y+(j>>3));
                if(!(c&255))c=0;
                auto [it,inserted]=colors.emplace(c,uint8_t(palette.size()));
                if(inserted){
                    require(palette.size()<256,"sky palette overflow");
                    palette.push_back(c);
                }
                block[j]=it->second;
            }
        }
        layer.colors=palette.size();layer.wide=palette.size()>16;
        layer.palette=data.put(palette.data(),palette.size());
        vector<uint16_t> table;
        map<array<uint8_t,64>,unsigned> offsets;
        for(const auto& block:blocks){
            auto [it,inserted]=offsets.emplace(block,0);
            if(inserted){
                if(all_of(block.begin(),block.end(),[&](uint8_t a){return a==block[0];}))
                    it->second=block[0]; // single colour, including fully transparent
                else if(layer.wide)it->second=data.put(block.data(),64);
                else{
                    uint8_t packed[32];
                    for(int i=0;i<32;i++)packed[i]=block[i*2]|(block[2*i+1]<<4);
                    it->second=data.put(packed,32);
                }
            }
            table.push_back(it->second);
        }
        layer.table=data.put(table.data(),table.size());
        require(data.pad()<=SkyPlanes::Capacity,"sky layers too large for DS");
        // Verify every packed texel before the source atlas goes away.
        for(unsigned k=0;k<blocks.size();k++)for(unsigned i=0;i<64;i++){
            int id=table[k];
            if(id>=256)id=layer.wide?data[id+i]:(data[id+i/2]>>((i&1)*4))&15;
            require(id==blocks[k][i],"sky texture readback");
        }
    }
    void pack(Buffer& buf,SkyAsset& sky,const Room& room){
        require(header.count==room.sky.count,"DS sky layer count");
        if(!header.count)return;
        static_assert(sizeof(SkyPlanes)<=256);
        memcpy(data.data(),&header,sizeof(header));
        sky.changing|=unsigned(data.size())<<1;
        buf.put(data.data(),data.size());
        printf("Sky %s %d layers %zu bytes\n",sceneFiles[room.info.location],header.count,data.size());
    }
};

