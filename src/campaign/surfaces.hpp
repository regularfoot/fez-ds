#pragma once
#include "pose.hpp"
namespace campaign {

// A surface is a 16 by 16 patch in its object's local coordinates. For
// each of the three possible planes, invert the projected basis once.
// Inner loops then walk the source texture using only integer additions.
struct Surface {
    int du,dv,eu,ev,zu,zv,rx,ry;
    bool setup(const Basis& b,int axis){
        int i=(axis+1)%3,j=(axis+2)%3;
        int ux=b.row[0][i],uy=b.row[1][i],vx=b.row[0][j],vy=b.row[1][j];
        int cross=ux*vy-uy*vx;
        if(cross>-131072&&cross<131072)return false;
        float scale=(1024.f*4096)/cross;
        du=int(roundf(vy*scale));dv=int(roundf(-uy*scale));
        eu=int(roundf(-vx*scale));ev=int(roundf(ux*scale));
        zu=b.row[2][i];zv=b.row[2][j];
        auto mag=[](int x){return x<0?-x:x;};
        rx=(mag(ux)+mag(vx))*8;ry=(mag(uy)+mag(vy))*8;
        return true;
    }
    void render(const Basis& b,const Face& f,Pixel* pixels,int16_t* depth,int stride=256)const{
        int u=b.apply(0,f.center);if(u+rx<0||u-rx>=256*4096)return;
        int v=b.apply(1,f.center);if(v+ry<0||v-ry>=192*4096)return;
        int x0=(u-rx)>>12,x1=(u+rx+4095)>>12,y0=(v-ry)>>12,y1=(v+ry+4095)>>12;
        if(x0<0)x0=0;
        if(y0<0)y0=0;
        if(x1>256)x1=256;
        if(y1>192)y1=192;
        int dx=x0*256+128-(u>>4),dy=y0*256+128-(v>>4);
        int sx=(8<<18)+dx*du+dy*eu,sy=(8<<18)+dx*dv+dy*ev;
        int dz=b.apply(2,f.center)+2048;
        const auto& ink=bank.materials[f.texture];
        // Pure yaw (e.g. the rotating Mother Cube) separates the
        // horizontal coordinate from the vertical one. Preserve the two
        // independent signed divisions in the original depth equation.
        if(((!dv&&!eu)||(!du&&!ev))&&x1-x0<=32){
            bool swap=!du;
            int column[32],offset[32],l=x1,r=x0;
            int a=swap?sy:sx,dx=(swap?dv:du)*256;
            int h=swap?zv:zu,v=swap?zu:zv;
            for(int x=x0;x<x1;x++,a+=dx){
                if(unsigned(a)>=(16u<<18))continue;
                if(l==x1)l=x;
                r=x+1;
                column[x-x0]=(a>>18)*(swap?16:1);
                offset[x-x0]=dz+((a>>10)-2048)*h/256;
            }
            if(r<=l)return;
            int c=swap?sx:sy,dy=(swap?eu:ev)*256;
            for(int y=y0;y<y1;y++,c+=dy){
                if(unsigned(c)>=(16u<<18))continue;
                int row=(c>>18)*(swap?1:16),shift=((c>>10)-2048)*v/256;
                for(int x=l;x<r;x++){
                    int t=column[x-x0]+row;
                    unsigned index=(ink.indices[t>>1]>>((t&1)*4))&15;
                    if(!index)continue;
                    int k=y*stride+x,d=(offset[x-x0]+shift)>>12;
                    if(d>=depth[k]){depth[k]=int16_t(d);pixels[k]=ink.palette[index];}
                }
            }
            return;
        }
        for(int y=y0;y<y1;y++,sx+=eu*256,sy+=ev*256){
            int a=sx,c=sy;
            for(int x=x0;x<x1;x++,a+=du*256,c+=dv*256){
                if(unsigned(a|c)>=(16u<<18))continue;
                int t=(a>>18)+16*(c>>18);
                int pair=ink.indices[t>>1];
                int index=(pair>>((t&1)*4))&15;
                if(!index)continue;
                int d=(dz+((a>>10)-2048)*zu/256+((c>>10)-2048)*zv/256)>>12;
                int k=y*stride+x;
                if(d>=depth[k]){depth[k]=int16_t(d);pixels[k]=ink.palette[index];}
            }
        }
    }
};
}
