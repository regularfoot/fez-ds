#pragma once
namespace campaign {
// At the stationary glasses viewpoint, test each face against the six
// cardinal directions once. The depth map borrows the old software frame.
// Only rectangles made entirely of opaque, fixed tiles can block a ray.
struct Face;
template<int Bits,class Cell=Face,int Closest=(Bits==5?6:10)>struct DepthCover {
    static constexpr int Half=1<<Bits,Side=2*Half;
    // The corner of the near rectangle stays within 0.34 blocks of the
    // rounded target. Seven trixels leave room for fixed-point rounding.
    static constexpr int Close=Closest;
    uint8_t* depth;
    uint16_t* inverse;
    void begin(){
        memset(depth,255,6*Side*Side);
        for(int i=9;i<2048;i++)inverse[i]=(1<<19)/i;
    }
    // ceil(n * Half / d) with the reciprocal rounded outwards. Depth and
    // positions are in sixteenths of a block, in the unrotated eye frame.
    int upper(int n,int d)const{
        constexpr int shift=19-Bits;
        if(d<9)return (n*Half+(n>0?d-1:0))/d;
        return (n*inverse[d]+(n>0?n:0)+(1<<shift)-1)>>shift;
    }
    // A long wall wraps onto adjacent cube faces. At a fixed slope
    // normal to the wall, the near and far depth of the entire angular
    // cell are known. Cover just the interval shared by both edges.
    void flank(int n,int z,int along,int x0,int x1,int y0,int y1){
        int k=(n+along)%3,d=z<0?-z:z;
        int stride=along==1?1:Side;
        for(int sign=0;sign<2;++sign){
            int near=(sign?-x1:x0)+4,far=(sign?-x0:x1)-4;
            if(far<=d+4)continue;
            if(near<9)near=9;
            if(far>2047)far=2047;
            int first=upper(d+4,far),end=-upper(4-d,near);
            if(first<9)first=9;
            if(end>Half)end=Half;
            auto map=depth+(2*k+sign)*Side*Side;
            for(int q=first;q<end;++q){
                int lo=-upper(4-d,q+1),hi=upper(d+4,q);
                if(lo<=Close||hi>=1016)continue;
                int a=Half+upper(y0+4,y0+4>0?lo:hi);
                int b=Half-upper(4-y1,4-y1>0?lo:hi);
                if(a<0)a=0;
                if(b>Side)b=Side;
                int pos=z<0?Half-1-q:Half+q;
                auto row=map+pos*(along==1?Side:1);
                for(int i=a;i<b;++i){
                    auto& sample=row[i*stride];
                    if(sample>(hi+3)/4)sample=(hi+3)/4;
                }
            }
        }
    }
    void include(const Cell& f,unsigned span){
        int axis=f.axis,u=f.center[(axis+1)%3]>>4,v=f.center[(axis+2)%3]>>4;
        int z=f.center[axis]>>4,d=z<0?-z:z;
        if(d<=Close||d>=1016)return;
        // The projection origin is 0.1 units behind the eye. Even for a diagonal
        // ray, a 1/4-block inset covers the shift and fixed-point error.
        int x0=u-8,y0=v-8;
        int x1=x0+16*int(span&63),y1=y0+16*int(span>>6);
        rectangle(axis,z,x0,x1,y0,y1);
    }
    void rectangle(int axis,int z,int x0,int x1,int y0,int y1){
        int d=z<0?-z:z;
        if(d<=Close||d>=1016)return;
        if(x1-x0>16)flank(axis,z,1,x0,x1,y0,y1);
        if(y1-y0>16)flank(axis,z,2,y0,y1,x0,x1);
        int u0=Half+upper(x0+4,d),u1=Half-upper(4-x1,d);
        int v0=Half+upper(y0+4,d),v1=Half-upper(4-y1,d);
        if(u0<0)u0=0;
        if(v0<0)v0=0;
        if(u1>Side)u1=Side;
        if(v1>Side)v1=Side;
        if(u0>=u1||v0>=v1)return;
        auto map=depth+(2*axis+(z<0))*Side*Side;
        for(int y=v0;y<v1;++y)for(int x=u0;x<u1;++x){
            auto& at=map[y*Side+x];
            if(at>(d+3)/4)at=(d+3)/4;
        }
    }
    bool hidden(const Cell& f,const int16_t (*edges)[3][3])const{
        if(f.object){
            auto e=edges[f.object];
            for(int i=0;i<3;i++)for(int j=0;j<3;j++)
                if(e[i][j]!=(i==j?128:0))return false;
        }
        int val[3]={f.center[0]>>4,f.center[1]>>4,f.center[2]>>4};
        int m=0;
        for(int k=0;k<3;++k){
            int d=val[k]<0?-val[k]:val[k];
            d-=(k==f.axis?0:8);
            if(d>m)m=d;
        }
        if(m<=12)return false;
        for(int axis=0;axis<3;++axis){
            int d=val[axis]<0?-val[axis]:val[axis];
            int lo=d-(axis==f.axis?0:8),hi=d+(axis==f.axis?0:8);
            if(hi<m)continue;
            int a=(axis+1)%3,b=(axis+2)%3;
            int i=val[a],j=val[b],du=a==f.axis?0:8,dv=b==f.axis?0:8;
            if((f.center[0]|f.center[1]|f.center[2])&15){
                if(f.center[a]&15)++du;
                if(f.center[b]&15)++dv;
                if(f.center[axis]&15){--lo;++hi;}
            }
            if(lo<=Close||hi>=2048)return false;
            int u0=Half-upper(du-i,i<du?lo:hi),u1=Half+upper(du+i,i>-du?lo:hi);
            int v0=Half-upper(dv-j,j<dv?lo:hi),v1=Half+upper(dv+j,j>-dv?lo:hi);
            if(u0<0)u0=0;
            if(v0<0)v0=0;
            if(u1>Side)u1=Side;
            if(v1>Side)v1=Side;
            if(u0>=u1||v0>=v1)return false;
            auto map=depth+(2*axis+(val[axis]<0))*Side*Side;
            int limit=lo>1016?255:(lo+3)/4;
            for(int y=v0;y<v1;++y)for(int x=u0;x<u1;++x)
                if(map[y*Side+x]>=limit)return false;
        }
        return true;
    }
};
using Cover=DepthCover<6>;
}
