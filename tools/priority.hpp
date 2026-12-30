#pragma once
#include "lens_cast.hpp"
#include <queue>
namespace vantage {
// A second sampling grid catches fragments smaller than one pixel in
// the first cube map. Only raise the priority of the closest opaque
// surface on rays that have no guaranteed coverage yet.
template<int N> static void protectGaps(Vec3 pos,const vector<Face>& faces,
                                         const vector<Pattern>& textures,vector<uint8_t>& order){
    struct Cover {float depth=1.e6f;uint16_t id=65535;};
    vector<Cover> hits(6*N*N);
    Rays<N> rays(pos);
    for(unsigned id=0;id<faces.size();++id){
        const auto& f=faces[id];
        if(f.object&&f.object!=ClosedCascade)continue;
        unsigned rank=(order[id>>1]>>(4*(id&1)))&15;
        if(rank>=4)continue;
        int side=f.axis&4?1:f.axis&8?-1:0;
        const auto& ink=textures[f.texture].indices;
        rays.cast(f.center,f.plane(),side,[&](int pixel,float depth,int i){
            auto& hit=hits[pixel];
            if(depth<hit.depth&&((ink[i>>1]>>(4*(i&1)))&15)){
                hit.depth=rank?depth:-1;
                hit.id=rank?uint16_t(id):65535;
            }
            return false;
        });
    }
    for(auto h:hits)if(h.id!=65535)order[h.id>>1]&=uint8_t(~(3u<<(4*(h.id&1))));
}

// The eye orbits behind the target. At a cliff, the ray through an
// LCD corner can pass an edge that filled the centred cubemap. Take
// one extra sample lattice on each side of the 0.1-block orbit. Keep
// only the nearest opaque trixel on a ray without an existing outline.
// Changing priority never removes a face, even through a moving door.
template<int N> static void protectOrbit(Vec3 target,float offset,const vector<Face>& faces,
                                          const vector<Pattern>& textures,vector<uint8_t>& order){
    struct Ray {float depth=1.e6f;uint16_t face=65535;};
    vector<Ray> hits(N*N);
    vector<uint8_t> exposed(faces.size());
    for(int dir=0;dir<6;++dir){
        auto pos=target;
        (dir<2?pos.x:dir<4?pos.y:pos.z)+=dir&1?offset:-offset;
        Rays<N> rays(pos);
        for(unsigned j=0;j<faces.size();++j){
            auto& f=faces[j];
            if(f.object&&f.object!=ClosedCascade)continue;
            unsigned grade=(order[j>>1]>>(4*(j&1)))&15;
            if(grade&SightDirectory::Hidden)continue;
            bool known=!grade||(grade&SightDirectory::Overlap);
            auto& ink=textures[f.texture].indices;
            int side=f.axis&4?1:f.axis&8?-1:0;
            rays.cast(f.center,f.plane(),side,[&](int pixel,float depth,int k){
                auto& q=hits[pixel-dir*N*N];
                if(depth<q.depth&&((ink[k>>1]>>(4*(k&1)))&15)){
                    q.depth=known?-1:depth;
                    q.face=known?65535:uint16_t(j);
                }
                return false;
            },dir);
        }
        for(auto& q:hits){
            if(q.face!=65535)exposed[q.face]=1;
            q={};
        }
    }
    for(unsigned j=0;j<faces.size();++j)if(exposed[j]){
        unsigned shift=(j&1)*4;
        auto& byte=order[j>>1];
        byte=uint8_t((byte&~(15u<<shift))|(SightDirectory::Nested<<shift));
    }
}

// The DS can run out of vertices even after all invisible faces have
// been culled. Preserve a connected silhouette before spending the last
// slots on multiple overlapping details of the same distant wall.
template<int N> static void balance(Vec3 pos,const vector<Face>& faces,
                                    const vector<Pattern>& textures,vector<uint8_t>& order){
    auto primary=[&](unsigned j){return !(order[j>>1]&(15u<<((j&1)*4)));};
    unsigned total=0;
    for(unsigned i=0;i<faces.size();++i)total+=primary(i);
    if(total<=1450)return;
    vector<vector<unsigned>> pixels(faces.size());
    vector<uint8_t> covered(6*N*N),keep(faces.size());
    Rays<N> rays(pos);
    using Score=pair<unsigned,unsigned>;
    priority_queue<Score> queue;
    for(unsigned i=0;i<faces.size();++i){
        auto& f=faces[i];
        if(f.object||!primary(i))continue;
        bool near=fabsf(f.center[0]-pos.x*16)<=64&&fabsf(f.center[1]-pos.y*16)<=64
               &&fabsf(f.center[2]-pos.z*16)<=64;
        keep[i]=near;
        int side=f.axis&4?1:f.axis&8?-1:0;
        const auto& ink=textures[f.texture].indices;
        rays.cast(f.center,f.plane(),side,[&](int pixel,float,int k){
            if((ink[k>>1]>>(4*(k&1)))&15){
                if(near)covered[pixel]=1;
                else pixels[i].push_back(pixel);
            }
            return false;
        });
        if(!pixels[i].empty())queue.push({unsigned(pixels[i].size()),i});
    }
    // Lazy maximum coverage. Adding a surface can only lower the score
    // of a later one, so only recompute the current head of the heap.
    // Three opaque samples on a 512-wide side keep the primary
    // contour without promoting every grazing pixel of a handrail.
    constexpr unsigned minimum=3;
    while(!queue.empty()){
        auto [old,i]=queue.top();queue.pop();
        if(old<minimum)break;
        unsigned fresh=0;
        for(auto p:pixels[i])fresh+=!covered[p];
        if(fresh!=old){
            if(fresh>=minimum)queue.push({fresh,i});
            continue;
        }
        keep[i]=1;
        for(auto p:pixels[i])covered[p]=1;
    }
    // The projected centre of a trixel may lie between rays. Use
    // the same offset lattice as protectGaps() to catch openings
    // that the primary lattice alone would not have sampled.
    constexpr int M=384;
    Rays<M> alternate(pos);
    vector<uint8_t> second(6*M*M);
    for(unsigned i=0;i<faces.size();++i)if(keep[i]){
        auto& f=faces[i];
        int side=f.axis&4?1:f.axis&8?-1:0;
        const auto& ink=textures[f.texture].indices;
        alternate.cast(f.center,f.plane(),side,[&](int pixel,float,int k){
            if((ink[k>>1]>>(4*(k&1)))&15)second[pixel]=1;
            return false;
        });
    }
    // One or two samples can still mark a real opening. Also test
    // individual trixels against neighbouring rays. A small shift
    // of the eye can bring a thin rail into view at a wall's edge.
    // Keep the remaining overlap ahead of ordinary detail so moving
    // machinery cannot displace the platform it is attached to.
    for(unsigned i=0;i<faces.size();++i){
        auto& f=faces[i];
        if(!primary(i)||f.object||keep[i])continue;
        bool rim=false;
        for(auto p:pixels[i])if(!covered[p]){rim=true;break;}
        if(!rim){
            int side=f.axis&4?1:f.axis&8?-1:0;
            const auto& ink=textures[f.texture].indices;
            auto marked=[&](int k){return (ink[k>>1]>>(4*(k&1)))&15;};
            auto empty=[&](int j,int){
                return !covered[j]||!covered[j+1]||!covered[j+N]||!covered[j+N+1];
            };
            rim=alternate.cast(f.center,f.plane(),side,[&](int j,float,int k){
                return !second[j]&&marked(k);
            })||fringe<N>(f.center,f.plane(),side,pos,marked,empty);
        }
        auto grade=rim?SightDirectory::Overlap:SightDirectory::Nested;
        order[i>>1]|=grade<<((i&1)*4);
    }
}

}
