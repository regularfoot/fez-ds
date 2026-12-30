#pragma once
#include "lens_outline.hpp"
// Flattening the static side views can leave gaps through a rail, a
// door jamb or the edge of a cornice. Restore just those unmerged
// source tiles which cover an opening in the simplified silhouette.
template<int n,class Map,class Filter,class Emit>
static void exposedTiles(const Room& room,const Map& original,const Map& packed,Filter accept,Emit emit){
    constexpr int front=65536,back=65537;
    using Pair=typename Map::value_type;
    struct Tile {
        const Pair* item;
        int center[3];
        int axis,sign;
        bool sparse=false,wire=false;
        int range=26;
        explicit Tile(const Pair& q):item(&q){
            auto [layer,d,z,x,y]=q.first;
            axis=d;
            sign=layer==front?1:layer==back?-1:0;
            center[d]=z;
            center[(d+1)%3]=16*x+8;
            center[(d+2)%3]=16*y+8;
        }
    };
    vector<Tile> skin,detail;
    for(auto& q:packed){
        int layer=get<0>(q.first);
        if(!layer||layer==front||layer==back)skin.emplace_back(q);
    }
    for(auto& q:original)if(accept(q)){
        auto& f=detail.emplace_back(q);
        {
            unsigned mass=0;
            unsigned u=0,v=0;
            for(unsigned k=0;k<256;++k)if(q.second[k]){
                ++mass;u|=1u<<(k&15);v|=1u<<(k>>4);
            }
            f.wire=n>=384&&mass>=8&&(!(u&(u-1))||!(v&(v-1)));
            if(n>=384&&mass>=3&&(!(u&(u-1))||!(v&(v-1)))){
                // Partial, one-trixel-wide ribs can disappear edge-on
                // between two control positions. Keep the actual depth
                // of a run of at least three, also at oblique corners.
                unsigned line=(!(u&(u-1)))?v:u;
                if(line&(line>>1)&(line>>2))f.range=mass==16?72:48;
            }
            f.sparse=mass>0&&mass<=(n>=384?128:256);
        }
    }
    if(detail.empty())return;
    vector<uint8_t> mask(6*n*n);
    vantage::Outline<Tile> outline(skin);
    outline.build();
    auto scan=[&](auto& rays,const Vec3* central=nullptr){
        static_assert(std::decay_t<decltype(rays)>::area<=n*n, "Silhouette resolution");
        fill(mask.begin(),mask.begin()+6*rays.area,0);
        for(auto& tile:skin){
            auto& ink=tile.item->second;
            rays.cast(tile.center,tile.axis,tile.sign,[&](int pixel,float depth,int i){
                if(ink[i]&&depth>=vantage::ClearDepth)mask[pixel]=1;
                return false;
            });
        }
        for(auto& tile:detail)if(tile.item){
            auto& patch=tile.item->second;
            bool visible=rays.cast(tile.center,tile.axis,tile.sign,[&](int pixel,float,int i){
                return !mask[pixel]&&patch[i];
            });
            if(!visible&&tile.sparse&&central){
                constexpr int side=2*std::decay_t<decltype(rays)>::half;
                visible=outline.template visible<side>(tile,*central,rays.eye,mask.data());
            }
            if(visible){emit(*tile.item);tile.item=nullptr;}
        }
    };
    // A view grazing the near plane can clip the simplified wall
    // while still exposing its neighbouring trixels. Preserve authored
    // relief within one tile of the eye even if another surface hides
    // every sample in the coarse silhouette map.
    auto nearWall=[&](Vec3 target){
        for(auto& q:detail)if(q.item){
            int near=q.range;
            if(fabsf(q.center[0]-target.x*16)<=near&&
               fabsf(q.center[1]-target.y*16)<=near&&
               fabsf(q.center[2]-target.z*16)<=near){
                emit(*q.item);q.item=nullptr;
            }
        }
    };
    vector<Vec3> visited;
    vantage::points(room,[&](Vec3 target){
        for(auto p:visited)if(p.x==target.x&&p.y==target.y&&p.z==target.z)return;
        visited.push_back(target);
        nearWall(target);
        vantage::orbit(target,[&](Vec3 p){
            vantage::Rays<n> rays(p);
            scan(rays,p.x==target.x&&p.y==target.y&&p.z==target.z?&p:nullptr);
        });
        // Also inspect the corners between the doors and a landing.
        constexpr int small=n>=384?128:96;
        for(float step:{-4.f,-2.f,-1.f,1.f,2.f,4.f}){
            Vec3 p=target;
            p.x+=step;
            vantage::Rays<small> alongX(p);
            scan(alongX);
            p.x=target.x;p.z+=step;
            vantage::Rays<small> alongZ(p);
            scan(alongZ);
        }
    });
    // These are positions reached by the controller, including drops,
    // foreground changes and floor snaps. Use them only for the outer
    // silhouette. A nearby sample must never decide runtime occlusion.
    constexpr int walk=n>=384?288:224;
    for(auto target:vantage::stops[room.info.location]){
        nearWall(target);
        vantage::orbit(target,[&](Vec3 p){
            vantage::Rays<walk> rays(p);
            bool center=p.x==target.x&&p.y==target.y&&p.z==target.z;
            scan(rays,center?&p:nullptr);
            // Adjacent recorded eyes can be 3/4 block apart. Include
            // intermediate approaches to a corner or a rising platform,
            // without treating the sampled mask as a runtime occluder.
            if(!center){
                Vec3 flank={target.x+5*(p.x-target.x),target.y+5*(p.y-target.y),target.z+5*(p.z-target.z)};
                vantage::Rays<128> next(flank);
                scan(next);
            }
        });
    }
}

template<class Map>
static void retainEdges(const Room& room,const Map& original,Map& packed){
    exposedTiles<512>(room,original,packed,[&](auto& q){
        return !get<0>(q.first)&&get<1>(q.first)!=1&&!packed.count(q.first);
    },[&](auto& q){packed.insert(q);});
}
