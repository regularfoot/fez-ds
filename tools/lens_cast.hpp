#pragma once
namespace vantage {
static vector<Vec3> stops[LocationCount];
static void readStops(const string& path){
    auto f=openFile(path,"rb");
    for(auto& room:stops){
        unsigned n=0;
        require(fread(&n,sizeof n,1,f.get())==1&&n<=1024,"Viewpoint count");
        room.resize(n);
        if(n)require(fread(room.data(),sizeof(Vec3),n,f.get())==n,"Viewpoint coordinates");
    }
    require(fgetc(f.get())==EOF&&!ferror(f.get()),"Trailing viewpoints");
}
template<class Visit>
void points(const Room& room,Visit visit){
    unsigned zoom=room.zoom();if(!zoom)zoom=2;
    float offset=(room.info.location==AreaZuCodeLoop?-4.f:4.f)/zoom;
    float lift=Player::Height*.5f+.3f+.075f*(offset-.3f);
    auto p=room.info.spawn;p.y+=lift;visit(p);
    for(unsigned j=0;j<room.info.portals;++j){
        auto& gate=room.doors[j];
        p=room.doorway(j);
        p.y+=lift;
        visit(p);
        float depth=gate.gateDepth()+.502f;
        if(room.depth(gate.side,p)<depth)
            visit(Room::unproject(gate.side,gate.center(),p.y,depth));
    }
}
// Six extremal offsets and the centre of the 0.1 unit first-person
// camera orbit. A few extra thousandths account for rounding on the DS.
// Samples can increase a tile's priority, never remove a visible face.
template<class Visit>
void orbit(Vec3 target,Visit visit){
    visit(target);
    for(float offset:{-.105f,.105f}){
        Vec3 p=target;
        p.x+=offset;visit(p);
        p=target;p.y+=offset;visit(p);
        p=target;p.z+=offset;visit(p);
    }
}
// An opaque trixel on a cornice can project between four adjacent
// cubemap samples. Check its centre against the surrounding silhouette
// before putting this surface behind the fully obscured planes.
template<int N,class Center,class Sample,class Visit>
bool fringe(const Center& center,int d,int facing,Vec3 p,Sample ink,Visit exposed){
    float mid[]={center[0]-p.x*16,center[1]-p.y*16,center[2]-p.z*16};
    if(facing&&facing*mid[d]>=0)return false;
    int a=(d+1)%3,b=(d+2)%3;
    for(int i=0;i<256;++i)if(ink(i)){
        float t[3];
        t[d]=mid[d];t[a]=mid[a]+(i&15)-7.5f;t[b]=mid[b]+(i>>4)-7.5f;
        int k=0;
        if(fabsf(t[1])>fabsf(t[k]))k=1;
        if(fabsf(t[2])>fabsf(t[k]))k=2;
        float z=fabsf(t[k]);
        if(z<3)continue;
        float part=(N/2)/z;
        int x=int(floorf(t[(k+1)%3]*part+(N/2-.5f)));
        int y=int(floorf(t[(k+2)%3]*part+(N/2-.5f)));
        if(unsigned(x)>=N-1||unsigned(y)>=N-1)continue;
        int pixel=N*N*(2*k+(t[k]<0))+N*y+x;
        if(exposed(pixel,i))return true;
    }
    return false;
}
// Ray centres on the six sides of a cube. Inputs are in trixels.
// Coordinates inside the patch follow the two other axes cyclically.
template<int N>struct Rays {
    static constexpr int half=N/2,area=N*N;
    float slope[N],inv[N],eye[3];
    explicit Rays(Vec3 pos):eye{pos.x*16,pos.y*16,pos.z*16}{
        for(int k=0;k<N;++k){
            slope[k]=(k+.5f-half)/half;
            inv[k]=1/slope[k];
        }
    }
    template<class P,class Visit>
    bool cast(const P* center,int d,int facing,Visit visit,int direction=-1)const{
        float mid[3],extent[3];
        for(int j=0;j<3;++j){
            mid[j]=center[j]-eye[j];
            extent[j]=j==d?0:8;
        }
        for(int k=0;k<3;++k)for(int sign:{-1,1}){
            if(direction>=0&&direction!=2*k+(sign<0))continue;
            const int a=(k+1)%3,b=(k+2)%3;
            float z=sign*mid[k];
            float hi=z+extent[k];
            if(hi<3||fabsf(mid[a])>hi+extent[a]||fabsf(mid[b])>hi+extent[b])continue;
            if(facing&&facing*mid[d]>=0)continue;
            float lo=max(3.f,z-extent[k]);
            auto lower=[&](float x){return max(0,int(floorf(half+half*x/(x<0?lo:hi))));};
            auto upper=[&](float x){return min(N,int(ceilf(half+half*x/(x<0?hi:lo))));};
            int x0=lower(mid[a]-extent[a]),x1=upper(mid[a]+extent[a]);
            int y0=lower(mid[b]-extent[b]),y1=upper(mid[b]+extent[b]);
            int start=(k*2+(sign<0))*area;
            for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
                float t=d==k?z:d==a?mid[a]*inv[x]:mid[b]*inv[y];
                if(t<lo||t>hi)continue;
                float dx=slope[x]*t-mid[a],dy=slope[y]*t-mid[b],dz=sign*(t-z);
                float u=(d==k?dx:d==a?dy:dz)+8;
                float v=(d==k?dy:d==a?dz:dx)+8;
                if(u<0||u>=16||v<0||v>=16)continue;
                if(visit(start+y*N+x,t,int(v)*16+int(u)))return true;
            }
        }
        return false;
    }
};
}

