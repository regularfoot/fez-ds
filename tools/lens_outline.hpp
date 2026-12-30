#pragma once
#include "lens_cast.hpp"
namespace vantage {
// A 1/4-block near plane is perpendicular to the current gaze.
// At a corner of the 72-degree LCD view a blocker can be clipped
// more than six trixels from the eye. Include a rounding allowance.
static constexpr float ClearDepth=6.5f;
// An oblique one-trixel rib can be narrower than a sample of the
// cubemap. Only for sparse patches near its outline, aim rays at the
// actual centre and just inside the four corners. Check both foreground
// and background against an index of the unchanged, flattened shell.
// This tree is built by the exporter only. It never goes into the ROM.
template<class Tile>
struct Outline {
    struct Branch {
        int lo[3],hi[3];
        unsigned first,last,left=0,right=0;
    };
    struct Ray {
        const float* p;
        float dir[3],inv[3],near;
        Ray(const float* eye,const Tile& f,int i,float x,float y):p(eye){
            for(int j=0;j<3;++j)dir[j]=f.center[j]-eye[j];
            dir[(f.axis+1)%3]+=(i&15)-7.5f+x;
            dir[(f.axis+2)%3]+=(i>>4)-7.5f+y;
            float depth=0;
            for(int j=0;j<3;++j){
                inv[j]=dir[j]?1/dir[j]:1.e19f;
                depth=max(depth,fabsf(dir[j]));
            }
            near=depth?ClearDepth/depth:2.f;
        }
        bool enters(const Branch& node)const{
            float a=near,b=1.e6f;
            for(int j=0;j<3;++j){
                float x=(node.lo[j]-p[j])*inv[j],y=(node.hi[j]-p[j])*inv[j];
                a=max(a,min(x,y));b=min(b,max(x,y));
                if(b<a)return false;
            }
            return true;
        }
        bool hits(const Tile& t)const{
            int k=t.axis,a=(k+1)%3,b=(k+2)%3;
            if(!dir[k]||t.sign*dir[k]>0)return false;
            float d=(t.center[k]-p[k])*inv[k];
            if(d<near)return false;
            float u=(p[a]-(t.center[a]-8))+dir[a]*d;
            float v=(p[b]-(t.center[b]-8))+dir[b]*d;
            return u>=0&&u<16&&v>=0&&v<16&&t.item->second[16*int(v)+int(u)];
        }
    };
    vector<Tile>& skin;
    vector<Branch> branches;
    explicit Outline(vector<Tile>& q):skin(q){}
    unsigned index(unsigned first,unsigned last){
        Branch n{};
        n.first=first;n.last=last;
        for(int k=0;k<3;++k)n.lo[k]=n.hi[k]=skin[first].center[k];
        for(unsigned j=first;j<last;++j)for(int k=0;k<3;++k){
            int x=skin[j].center[k],r=k==skin[j].axis?0:8;
            n.lo[k]=min(n.lo[k],x-r);
            n.hi[k]=max(n.hi[k],x+r);
        }
        if(last-first>8){
            int k=0;
            for(int i=1;i<3;++i)if(n.hi[i]-n.lo[i]>n.hi[k]-n.lo[k])k=i;
            auto p=skin.begin();
            unsigned mid=(first+last)/2;
            nth_element(p+first,p+mid,p+last,[=](const Tile& a,const Tile& b){
                return a.center[k]<b.center[k];
            });
            n.left=index(first,mid);
            n.right=index(mid,last);
        }
        branches.push_back(n);
        return unsigned(branches.size()-1);
    }
    void build(){if(!skin.empty())index(0,skin.size());}
    bool covered(const Ray& r,unsigned j)const{
        auto& n=branches[j];
        if(!r.enters(n))return false;
        if(n.right)return covered(r,n.left)||covered(r,n.right);
        for(unsigned k=n.first;k<n.last;++k)if(r.hits(skin[k]))return true;
        return false;
    }
    template<int N>
    bool visible(const Tile& tile,Vec3 pos,const float* eye,const uint8_t* mask)const{
        auto opaque=[&](int i){return tile.item->second[i]!=0;};
        auto test=[&](int pixel,int i){
            int x=pixel%N,y=(pixel/N)%N;
            int lo=x&&y&&x+2<N&&y+2<N?-1:0;
            bool next=false;
            for(int a=lo;a<=1-lo;++a)
                for(int b=lo;b<=1-lo;++b)if(!mask[pixel+N*a+b])next=true;
            if(!next)return false;
            // Long, one-trixel-wide strips in relief must retain their
            // original depth if the outline falls between samples.
            if(tile.wire)return true;
            auto through=[&](float u,float v){
                Ray r(eye,tile,i,u,v);
                return r.near<=1&&r.dir[tile.axis]&&
                       (branches.empty()||!covered(r,unsigned(branches.size()-1)));
            };
            constexpr float edge=.5f-1.f/512;
            return through(0,0)||through(-edge,-edge)||through(edge,-edge)||
                   through(-edge,edge)||through(edge,edge);
        };
        return fringe<N>(tile.center,tile.axis,tile.sign,pos,opaque,test);
    }
};
}

