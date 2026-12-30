#pragma once
#include <math.h>

namespace glasses {
// Vertex positions are relative to the nearest trixel. Keep the actual
// target in Q12 and add the 0.1 unit dolly along the camera axis only.
// This is shared by the launch village and the streamed campaign.
struct Optics {
    static constexpr int Rear=410;
    int residual[3]{};
    int back[3]{};
    static int rounded(float x){return int(x+(x<0?-.5f:.5f));}
    void target(const int* pos,float x,float y,float z){
        residual[0]=pos[0]*256-rounded(x*4096);
        residual[1]=pos[1]*256-rounded(y*4096);
        residual[2]=pos[2]*256-rounded(z*4096);
    }
    void rotate(int c,int s,int t,int h){
        int radius=(Rear*t+2048)>>12;
        back[0]=((radius*s+2048)>>12)-residual[0];
        back[1]=((Rear*h+2048)>>12)-residual[1];
        back[2]=((radius*c+2048)>>12)-residual[2];
    }
    template<class Lens>
    void matrix(const Lens& view,int* m)const{
        for(int i=0;i<3;i++){
            int u,v,d;
            view.project(i==0?4096:0,i==1?4096:0,i==2?4096:0,u,v,d);
            *m++=(4228*u+2048)>>12; *m++=(5638*v+2048)>>12;
            *m++=(4112*d+2048)>>12; *m++=d;
        }
        int u,v,d;
        view.project(residual[0],residual[1],residual[2],u,v,d);
        d+=Rear;
        *m++=(4228*u+32768)>>16;*m++=(5638*v+32768)>>16;
        *m++=((4112*d+32768)>>16)-128;*m=(d+8)>>4;
    }
};

// Digital pad version of Game::sightStep. The scene buffer is temporarily
// occupied by GPU data, so only the angular state can be advanced here.
// Keep the original 256-step axes for the baked meshes and save the
// fractional step for the basis, panorama, stars and visibility key.
struct HeadTurn {
    static constexpr float step=.02454369260617026f;
    float x=0,y=0;
    static int nearest(float f){return int(f+(f<0?-.5f:.5f));}
    int heading(int yaw)const{return (256*yaw+nearest(x*256))&65535;}
    int elevation(int pitch)const{return 256*pitch+nearest(y*256);}
    bool turn(int& yaw,int& pitch,float dx,float dy){
        if(!dx&&!dy)return false;
        int from=heading(yaw),height=elevation(pitch);
        float tilt=(pitch+y)*step;
        float cp=cosf(tilt),sp=sinf(tilt);
        float target=asinf(fmaxf(-.7f,fminf(.7f,sinf(tilt-.4f*dy))));
        float side=sinf(-.5f*dx)*cosf(target-tilt);
        float back=cosf(-.5f*dx)*cosf(target-tilt);
        float up=sinf(target-tilt);
        float arc=acosf(fminf(1,back));
        float k=arc>.0001f?sinf(arc*.1f)/sinf(arc):.1f;
        back=cosf(arc*.1f);
        x+=atan2f(side*k,cp*back-sp*up*k)/step;
        int move=nearest(x);
        yaw=(yaw+move)&255;x-=move;
        y=asinf(fmaxf(-.625f,fminf(.7f,sp*back+cp*up*k)))/step;
        pitch=nearest(y);y-=pitch;
        return heading(yaw)!=from||elevation(pitch)!=height;
    }
};
}

