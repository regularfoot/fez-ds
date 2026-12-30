#pragma once
// Each group uses a whole number of sectors. Leave the entire atlas
// raw unless we can load it before the first turn and save at least
// one sector. The unchanged mobile prefix also serves WorldBank::approach.
static void storeAtlas(const Listing& e,Buffer& buf,const vector<Pattern>& textures){
    unsigned base=buf.size();
    unsigned prefix=e.mobilePatterns,n=e.patterns;
    require(n==textures.size()&&prefix<=n,"Invalid material range");
    if(n>prefix&&n<=32768&&e.size+AtlasPages::raw(e)<=Reserve){
        buf.put(textures.data(),prefix);
        unsigned header=buf.pad(512);
        buf.resize(header+AtlasPages::Directory);
        unsigned page=0;
        vector<uint8_t> data(AtlasPages::Count*sizeof(Pattern));
        for(unsigned i=prefix;i<n;){
            unsigned block=AtlasPages::chunk(n-i);
            int raw=int(block*sizeof(Pattern));
            auto input=textures.data()+i;
            int size=LZ4_compress_HC(reinterpret_cast<const char*>(input),
                                          reinterpret_cast<char*>(data.data()),raw,raw,9);
            uint16_t part=(size>0&&size<raw)?size:raw;
            memcpy(buf.data()+header+2*page,&part,sizeof part);
            if(part==raw)buf.put(input,block);
            else buf.put(data.data(),part);
            buf.pad(512);++page;i+=block;
        }
        unsigned bytes=buf.size()-e.mesh;
        if(bytes<bufWidth(AtlasPages::raw(e))){
            auto& flags=reinterpret_cast<Local*>(buf.data())->flags;
            require(!(flags&~(63u|Local::Split|Local::Gates))&&bytes/512<65536,"Glasses atlas length");
            flags|=Local::PackedAtlas|((bytes/512)<<8);
            return;
        }
        buf.resize(base);
    }
    buf.put(textures.data(),n);
    buf.pad(512);
}

