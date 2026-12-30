#pragma once
#include "arc_bank.hpp"
// Preserve the original bank as a logical byte stream. The camera bank
// adds independent 15-degree samples for ordinary, playable turns.
static void makeTurnBank(const char* original,const char* dest){
    using namespace campaign::turns;
    auto file=openFile(original,"rb");
    require(!fseek(file.get(),0,SEEK_END),"Scene size");
    unsigned bytes=ftell(file.get());
    require(bytes>sizeof(Index)&&bytes<Extra,"Scene bounds");
    rewind(file.get());
    auto index=make_unique<Index>();
    require(fread(index.get(),sizeof(Index),1,file.get())==1&&index->magic==campaign::Magic,"Scene header");
    rewind(file.get());
    unsigned count=(bytes+Mask)/Unit;
    vector<unsigned> table(count);
    vector<bool> direct(count);
    for(const auto& l:index->levels){
        unsigned low=l.local+l.view[0].start,high=l.local+l.mesh;
        require(low<=high&&high<=bytes,"Scene sheet range");
        for(unsigned j=low/Unit;j<(high+Mask)/Unit;j++)direct[j]=true;
    }
    vector<Quarter> book(LocationCount);
    vector<Buffer> angles(LocationCount);
    atomic<unsigned> next{0};
    mutex decoder;
    vector<thread> workers;
    auto generate=[&](){
        for(;;){
            unsigned i=next++;
            if(i>=LocationCount)return;
            // ELDERS has its own cinematic orbit and wide stone cache.
            const auto& l=index->levels[i];
            if(i==Elders||(l.info.flags&2))continue;
            string name=dir+"/"+sceneFiles[i];
            auto mesh=openFile(name+".bin","rb"),atlas=openFile(i?name+"-atlas.bin":dir+"/atlas.bin","rb");
            Room r;
            require(r.read(mesh.get())&&r.info.location==i&&r.rotatable(),"Turn room");
            unique_lock<mutex> lock(decoder);
            SceneArt art(r,mesh.get(),atlas.get());
            lock.unlock();
            auto& record=book[i];
            for(unsigned a=0;a<Views;a++){
                art.view(a,record.view[a],angles[i],false,true);
                require(l.size+512+record.view[a].count*sizeof(Stamp)<=Reserve,"Turn stamp count");
            }
            record.enabled=1;
        }
    };
    unsigned jobs=4;
    if(auto option=getenv("FEZ_EXPORT_JOBS")){
        jobs=unsigned(strtoul(option,nullptr,10));
        require(jobs&&jobs<=LocationCount,"Invalid workers");
    }
    for(unsigned j=0;j<jobs;j++)workers.emplace_back(generate);

    auto output=openFile(dest,"wb");
    auto write=[&](const void* data,unsigned n){
        if(n)require(fwrite(data,1,n,output.get())==n,"Writing compact scene data");
    };
    turns::Header h{};
    h.magic=turns::Magic;h.original=bytes;
    unsigned first=bufWidth(sizeof h+count*4);
    require(!fseek(output.get(),first,SEEK_SET),"Scene directory");
    alignas(4) uint8_t plain[Unit]{},packed[Unit]{},check[Unit]{};
    for(unsigned j=0;j<count;j++){
        unsigned n=min(Unit,bytes-j*Unit);
        require(fread(plain,1,n,file.get())==n,"Reading scene payload");
        if(n<Unit)memset(plain+n,0,Unit-n);
        unsigned at=ftell(output.get());
        require(!(at%512)&&at/512<(Direct>>12),"Scene sector range");
        int z=direct[j]?0:LZ4_compress_HC(reinterpret_cast<char*>(plain),
                                  reinterpret_cast<char*>(packed),Unit,Unit,10);
        if(z<=0||bufWidth(z)==Unit){
            table[j]=Direct|at;
            write(plain,Unit);
        }else{
            require(fez::packed::decode(packed,z,check,Unit)&&!memcmp(plain,check,Unit),"Scene round trip");
            table[j]=((at/512)<<12)|unsigned(z);
            memset(packed+z,0,bufWidth(z)-z);
            write(packed,bufWidth(z));
        }
    }
    for(unsigned j=count-1;j>0;j--)
        if((table[j]&table[j-1]&Direct))table[j-1]|=min(511u,1+(table[j]&511));
    for(auto& th:workers)th.join();
    h.extra=ftell(output.get());
    unsigned offset=LocationCount*512,rooms=0;
    for(unsigned i=0;i<LocationCount;i++){
        if(book[i].enabled){
            rooms++;
            for(auto& view:book[i].view)
                view.start+=Extra+offset-index->levels[i].local;
        }
        offset+=angles[i].size();
    }
    write(book.data(),LocationCount*512);
    for(auto& b:angles)write(b.data(),b.size());
    h.end=ftell(output.get());
    require(h.end==h.extra+offset,"Turn bank size");
    rewind(output.get());write(&h,sizeof h);write(table.data(),count*4);
    require(!fflush(output.get()),"Finishing scene bank");
    printf("Rotations: %u rooms, %u new poses. Core %u -> %u, total %u bytes.\n",rooms,rooms*Views,bytes,h.extra,h.end);
}
