// Sample actual ledge depths and drop heights. A horizontal offset from
// the door alone misses changes of plane (notably the industrial town).
#include "world_fixture.hpp"
#include "approach.hpp"
#include "lens_path.hpp"
using namespace walk;

int main(int argc,char** argv){
    bool replay=argc==5&&std::string(argv[4])=="--trail";
    assert(argc==3||argc==4||replay);
    load(argv[1]);
    g.replayEpoch=604800;
    // The full run changes room state (including the water-tower zoom).
    // Generate it in a separate process from fresh entrance fixtures.
    Stops path[LocationCount];
    if(replay)trail(g,argv[3],path,[](unsigned,Vec3){});
    else if(argc==4){
        auto src=fopen(argv[3],"rb");assert(src);
        for(auto& stops:path){
            unsigned count=0;
            assert(fread(&count,sizeof count,1,src)==1&&count<=1024);
            stops.resize(count);
            if(count)assert(fread(stops.data(),sizeof(Vec3),count,src)==count);
        }
        assert(fgetc(src)==EOF&&!ferror(src));
        fclose(src);
    }
    auto fp=fopen(argv[2],"wb");assert(fp);
    unsigned total=0,added=0;
    for(unsigned i=0;i<LocationCount;++i){
        Stops stops;
        auto& r=g.levels[i];auto& h=r.info;
        if(!replay&&r.outside()&&i!=AreaQuantum){
            for(unsigned j=0;j<std::max(1u,h.portals);++j){
                // Six ticks move the eye by about half a block. Keep
                // collision-driven changes of depth and height in the
                // sample set even on a short walk from a doorway.
                for(unsigned length=0;length<=72;length+=6)for(unsigned keys:{testpad::Right,testpad::Left}){
                    if(!length&&keys!=testpad::Right)continue;
                    testpad::arrival(g,i,j);
                    if(h.portals){r.side=r.doors[j].side;g.player.pos=r.doorway(j);}
                    else{r.side=r.front();g.player.pos=h.spawn;}
                    g.player.background=false;
                    for(unsigned k=0;k<length;++k)g.tick(testpad::decode(keys,k?keys:0));
                    for(unsigned k=0;k<25;++k)g.tick({});
                    if(g.location!=i)continue;
                    auto p=g.sightPoint();
                    if(!nearby(stops,p,.0625f))stops.push_back(p);
                }
            }
        }
        for(auto p:path[i])if(!nearby(stops,p,.001f)){
            stops.push_back(p);++added;
        }
        unsigned n=stops.size();total+=n;
        assert(fwrite(&n,sizeof n,1,fp)==1);
        if(n)assert(fwrite(stops.data(),sizeof(Vec3),n,fp)==n);
    }
    assert(fclose(fp)==0);
    printf("%u inspection positions (%u additional stops from the route)\n",total,added);
}
