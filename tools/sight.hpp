#pragma once
#include "priority.hpp"
#include "cover.hpp"
#include "lens_planes.hpp"
namespace vantage {
// Rank opaque texels once with all objects at rest, once with only
// the stationary shell. Moving a gate cannot lower the importance of
// the wall behind it. The runner-up must be the next nearest surface, regardless of mesh order.
struct Hit {
    float depth=1e6f,next=1e6f;
    unsigned first=~0u,second=~0u;
    void put(unsigned id,float t){
        if(t<depth){
            next=depth;second=first;
            first=id;
            depth=t;
        }else if(t<next){next=t;second=id;}
    }
};
struct Tally {
    unsigned count=0;
    bool unique=false,behind=false;
    int rank(unsigned minimum)const{return count>=minimum||unique?0:count?1:behind?2:3;}
};
struct SightSample {
    Hit solid,all;
    void put(unsigned id,float t,bool fixed){
        all.put(id,t);
        if(fixed)solid.put(id,t);
    }
    void add(vector<Tally>& total,vector<Tally>& terrain){
        auto record=[](const Hit& h,vector<Tally>& tally){
            auto& item=tally[h.first];
            ++item.count;
            if(h.second==~0u)item.unique=true;
            else tally[h.second].behind=true;
        };
        record(all,total);
        if(solid.first!=~0u)record(solid,terrain);
        *this={};
    }
};
// Only guaranteed occlusion by fixed opaque scenery can set bit 2.
// The CPU ignores this bit when the object has changed pose. Signed
// surfaces crossing the eye orbit are never used as occluders.
template<int Bits>
struct Shield {
    using Raster=DepthCover<Bits>;
    vector<uint8_t> data;
    uint16_t inverse[2048];
    Raster depth;
    Shield():data(6*Raster::Side*Raster::Side),depth{data.data(),inverse}{}
    void bake(const vector<Face>& faces,const int16_t* p,vector<uint8_t>& order){
        int eye[3];
        for(int k=0;k<3;++k)eye[k]=(p[k]+2)>>2;
        auto local=[&](Face& f){
            int d=f.plane();
            int x=4*f.center[d]-p[d];
            if((f.axis&4)&&x>=-7)return false;
            if((f.axis&8)&&x<=7)return false;
            for(int k=0;k<3;++k){
                int y=f.center[k]-eye[k];
                if(y<-2032||y>2032)return false;
                f.center[k]=16*y;
            }
            f.axis=d;return true;
        };
        depth.begin();
        for(auto f:faces){
            auto span=f.axis>>4;
            if(!span||f.object||!local(f))continue;
            depth.include(f,span);
        }
        for(unsigned j=0;j<faces.size();++j){
            auto f=faces[j];
            if(f.object>=FindBegin||!local(f))continue;
            f.object=0;
            if(depth.hidden(f,nullptr))order[j>>1]|=4u<<(4*(j&1));
        }
    }
};
static void tables(const Room& room,const vector<Face>& faces,const vector<Pattern>& textures,Buffer& buf){
    if(faces.size()<=1450||!room.outside())return;
    require(faces.size()<65535,"Glasses mesh too large");
    Shield<8> shield;
    using PlaneCover=campaign::planes::PlaneCover;
    const auto inkBounds=PlaneCover::bounds(textures);
    SightDirectory page{};
    auto ptr=buf.pad(512);
    reinterpret_cast<Local*>(buf.data())->flags|=Local::Sight;
    auto store=[&](Vec3 pos,auto scale){
        constexpr int N=decltype(scale)::value;
        int x=page.key(pos.x),y=page.key(pos.y),z=page.key(pos.z);
        for(unsigned i=0;i<page.count;++i){
            auto a=page.point(i);
            if(x==a[0]&&y==a[1]&&z==a[2])return;
        }
        require(page.count<page.Capacity,"Too many entrances");
        auto key=page.point(page.count++);
        key[0]=x;key[1]=y;key[2]=z;
        constexpr int minimum=N*N/16384;
        const float eye[]={pos.x*16,pos.y*16,pos.z*16};
        vector<SightSample> view(6*N*N);
        vector<uint8_t> sky(view.size());
        vector<Tally> tally(faces.size()),terrain(faces.size());
        orbit(pos,[&](Vec3 p){
            Rays<N> rays(p);
            for(unsigned id=0;id<faces.size();++id){
                auto& f=faces[id];
                // Collectibles are stored in model space.
                if(f.object>=FindBegin)continue;
                bool immobile=!f.object||f.object==ClosedCascade;
                int side=f.axis&4?1:f.axis&8?-1:0;
                const auto& ink=textures[f.texture].indices;
                rays.cast(f.center,f.plane(),side,[&](int pixel,float depth,int i){
                    if((ink[i>>1]>>(4*(i&1)))&15)view[pixel].put(id,depth,immobile);
                    return false;
                });
            }
            if(p.x==pos.x&&p.y==pos.y&&p.z==pos.z)
                for(unsigned j=0;j<view.size();++j)sky[j]=view[j].solid.first==~0u;
            for(auto& h:view)if(h.all.first!=~0u)h.add(tally,terrain);
        });
        vector<uint8_t> order(page.stride(faces.size()));
        for(unsigned id=0;id<faces.size();++id){
            auto& f=faces[id];
            bool near=true;
            for(int j=0;j<3;++j)if(fabsf(f.center[j]-eye[j])>24)near=false;
            unsigned rank=near?0:min(tally[id].rank(minimum),terrain[id].rank(minimum));
            order[id>>1]|=rank<<((id&1)*4);
        }
        shield.bake(faces,key,order);
        // A visible ray may rely entirely on small fragments. Protect
        // the nearest of them if none of the major surfaces covers it.
        // Re-use the scratch buffer cleared by the final orbit sample.
        auto grade=[&](unsigned id){return (order[id>>1]>>(4*(id&1)))&15;};
        Rays<N> rays(pos);
        for(unsigned id=0;id<faces.size();++id){
            auto& f=faces[id];
            if(f.object&&f.object!=ClosedCascade)continue;
            unsigned prior=grade(id);
            if(prior>=4)continue;
            int side=f.axis&4?1:f.axis&8?-1:0;
            const auto& ink=textures[f.texture].indices;
            rays.cast(f.center,f.plane(),side,[&](int pixel,float depth,int i){
                if((ink[i>>1]>>(4*(i&1)))&15)view[pixel].solid.put(id,prior?depth:-1);
                return false;
            });
        }
        // Keep subpixel details around the outline at the same priority
        // as a one-pixel feature, without overriding proven occlusion.
        for(auto& h:view)if(h.solid.first!=~0u&&h.solid.depth>0){
            unsigned id=h.solid.first;
            order[id>>1]&=uint8_t(~(3u<<((id&1)*4)));
        }
        for(unsigned id=0;id<faces.size();++id){
            auto& f=faces[id];
            unsigned prior=grade(id);
            if(!prior||prior>=4||f.object>=FindBegin)continue;
            int side=f.axis&4?1:f.axis&8?-1:0;
            const auto& ink=textures[f.texture].indices;
            auto mask=[&](int i){return (ink[i>>1]>>(4*(i&1)))&15;};
            auto empty=[&](int j,int){return sky[j]|sky[j+1]|sky[j+N]|sky[j+N+1];};
            if(fringe<N>(f.center,f.plane(),side,pos,mask,empty)){
                // A tiny fragment already sampled on exposed terrain
                // gets the same protection as the large surfaces.
                int shift=(id&1)*4;
                auto& flags=order[id>>1];
                flags=uint8_t((flags&~(3u<<shift))|((prior==1?0u:1u)<<shift));
            }
        }
        PlaneCover(faces,inkBounds,key).mark(faces,order);
        // Interleave with the 256 or 512 sample grid used above.
        protectGaps<384>(pos,faces,textures,order);
        balance<512>(pos,faces,textures,order);
        unsigned available=0;
        for(unsigned id=0;id<faces.size();++id)
            available+=!(grade(id)&SightDirectory::Hidden);
        if(available>1450){
            protectOrbit<512>(pos,.075f,faces,textures,order);
            protectOrbit<768>(pos,.125f,faces,textures,order);
        }
        int bytes=int(order.size());
        vector<char> payload(LZ4_compressBound(bytes));
        int size=LZ4_compress_HC(reinterpret_cast<const char*>(order.data()),
                                      payload.data(),bytes,int(payload.size()),9);
        if(size>0&&bufWidth(size)<order.size()){
            page.packed(page.count-1)=size;
            buf.put(payload.data(),size);
            buf.pad(512);
        }else buf.put(order.data(),order.size());
    };
    points(room,[&](Vec3 pos){store(pos,integral_constant<int,512>{});});
    // A long room needs the extra depth map most after walking away
    // from a door. Cache only distinct stops reached by actual movement.
    // A cache miss still uses the live view, including moving platforms.
    if(faces.size()>5000)for(Vec3 pos:stops[room.info.location]){
        store(pos,integral_constant<int,256>{});
    }
    buf.insert(buf.begin()+ptr,page.bytes(),uint8_t(0));
    memcpy(buf.data()+ptr,&page,page.bytes());
}
}

