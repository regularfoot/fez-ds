#pragma once
#include "lens_edges.hpp"
#include <tuple>
struct Facets {
    using Patch = array<Pixel,256>;
    using LocationKey = tuple<int,int,int,int,int>;
    map<LocationKey,Patch> faces;
    int layer=0;
    bool outside=false;
    LocationKey marking{};
    int sloped=0;
    void triangle(const Vertex& a,const Vertex& b,const Vertex& c,int size,const vector<uint32_t>& tex) {
        auto vec=[](const Vertex& v){return array<int,3>{v.x,v.y,v.z};};
        auto v0=vec(a),v1=vec(b),v2=vec(c);
        auto area=[&](int i,int j){return (v1[i]-v0[i])*(v2[j]-v0[j])-(v1[j]-v0[j])*(v2[i]-v0[i]);};
        int d=0;
        for(int i=1;i<3;i++)if(abs(area((i+1)%3,(i+2)%3))>abs(area((d+1)%3,(d+2)%3)))d=i;
        int u=(d+1)%3,v=(d+2)%3;
        double det=area(u,v);
        if(det==0)return;
        if(v0[d]!=v1[d]||v0[d]!=v2[d])sloped++;
        int lo=(min({v0[u],v1[u],v2[u]})>>2),right=(max({v0[u],v1[u],v2[u]})+3)>>2;
        int bottom=(min({v0[v],v1[v],v2[v]})>>2),top=(max({v0[v],v1[v],v2[v]})+3)>>2;
        for(int y=bottom;y<top;y++)for(int x=lo;x<right;x++){
            int dx=x*4+2-v0[u],dy=y*4+2-v0[v];
            double j=(dx*(v2[v]-v0[v])-dy*(v2[u]-v0[u]))/det;
            double k=(dy*(v1[u]-v0[u])-dx*(v1[v]-v0[v]))/det,i=1-j-k;
            if(min({i,j,k})< -1e-8)continue;
            auto coord=[&](double p){return clamp(int(p*size/16384.+1e-7),0,size-1);};
            int s=coord(i*a.u+j*b.u+k*c.u),t=coord(i*a.v+j*b.v+k*c.v);
            auto ink=tex.at((t&~7)*size+(s&~7)*8+spread(s)+2*spread(t));
            if((ink&255)<128)continue;
            int z=int(round((i*v0[d]+j*v1[d]+k*v2[d])/4));
            auto& block=faces[{layer,d,z,x>>4,y>>4}];
            block[(y&15)*16+(x&15)]=rgb((ink>>24)*(i*a.r+j*b.r+k*c.r)/255+.5,
                ((ink>>16)&255)*(i*a.g+j*b.g+k*c.g)/255+.5,((ink>>8)&255)*(i*a.b+j*b.b+k*c.b)/255+.5);
        }
    }
    void flatten(unsigned level=~0u,const Room* room=nullptr) {
        // The entire interior fits after view culling, including both
        // halves of the parlor. Only simplify the static outdoor terrain.
        if(!outside)return;
        // The small gaps under the slatted pier and between the mine
        // beams have their own side faces in the perspective export.
        // Leave those parts at a finer depth than the distant scenery.
        auto spacing=[&](int axis,int depth,int i,int j){
            int p[3];
            p[axis]=depth>>4;p[(axis+1)%3]=i;p[(axis+2)%3]=j;
            int x=p[0],y=p[1],z=p[2];
            if(level==Lighthouse&&axis!=1&&y==19&&x>=26&&x<=40&&z>=24&&z<=32)return 2;
            if(level==AreaMineA&&x>=20&&x<=25&&z>=19&&z<=24&&y==41)return 1;
            if(level==AreaMineA&&x>=22&&x<=26&&z>=19&&z<=25&&(y==35||y==36))return 2;
            return 16;
        };
        decltype(faces) result;
        map<LocationKey,vector<pair<int,const Patch*>>> layers;
        for(auto& [key,patch]:faces){
            auto [tag,d,z,x,y]=key;
            if(tag&&tag<65536){result[key]=patch;continue;}
            int stride=spacing(d,z,x,y);
            layers[{tag,d,((z+stride/2)&~(stride-1)),x,y}].push_back({z,&patch});
        }
        for(auto& [key,stack]:layers){
            auto [tag,d,k,x,y]=key;
            if(key==marking){result[key]=faces.at(key);continue;}
            Patch b{};
            int at=k, weight=-1;
            for(auto& [z,p]:stack){
                int n=0;
                for(int i=0;i<256;i++)if(auto c=(*p)[i]){
                    b[i]=c;n++;
                }
                if(n>weight||(n==weight&&abs(z-k)<abs(at-k))){weight=n;at=z;}
            }
            result[{tag,d,at,x,y}]=b;
        }
        if(room)retainEdges(*room,faces,result);
        faces.swap(result);
    }
    // When the exporter rounds the depth of a mural to its backing
    // wall, submitting both polygons produces alternating scanlines on
    // the DS. Resolve the visible texel once for each side. Keep the
    // underlying stone through holes and on the undecorated reverse.
    void coat(int front,int back){
        for(auto it=faces.begin();it!=faces.end()&&get<0>(it->first)==0;){
            auto base=it++;
            auto [layer,d,z,x,y]=base->first;
            LocationKey a{front,d,z,x,y},b{back,d,z,x,y};
            if(!faces.count(a)&&!faces.count(b))continue;
            for(auto& key:{a,b}){
                auto& plane=faces[key];
                for(int i=0;i<256;++i)if(!plane[i])plane[i]=base->second[i];
            }
            faces.erase(base);
        }
    }
    using Palette=array<Pixel,16>;
    static int distance(Pixel a,Pixel b){
        int r=(a&31)-(b&31),g=((a>>5)&31)-((b>>5)&31),blue=((a>>10)&31)-((b>>10)&31);
        return 2*r*r+3*g*g+blue*blue;
    }
    static int nearest(Pixel c,const Palette& p){
        if(!c)return 0;
        int best=1;
        for(int i=2;i<16&&p[i];i++)if(distance(c,p[i])<distance(c,p[best]))best=i;
        return best;
    }
    static Palette colors(const Patch& p){
        map<Pixel,int> count;
        for(auto c:p)if(c)count[c]++;
        Palette pal{};
        for(int j=1;j<=15&&!count.empty();j++){
            int top=-1;
            for(auto [c,n]:count) {
                int score=j==1?n:(n+3)*distance(c,pal[nearest(c,pal)]);
                if(score>top){top=score;pal[j]=c;}
            }
            count.erase(pal[j]);
        }
        sort(pal.begin()+1,find(pal.begin()+1,pal.end(),0));
        return pal;
    }
};
