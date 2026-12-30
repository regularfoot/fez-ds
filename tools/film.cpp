// The original film emits screen-space triangles. Rasterise those offline
// so large particle scenes need no floating-point work on the ARM9.
#include "endfilm.hpp"
#include "audio.hpp"
#include "opening.hpp"
#include "packed.hpp"
#include <lz4hc.h>
#include "movie.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace fez;
using F=Finale;
using Fx=audio::Sound;
using opening::Film;
constexpr int W=256,H=192,S=2;
static Vertex vertices[600000];
static uint32_t bitmap[512*256];
static uint8_t noise[1024*512],wave[128*64*3];
static float endInSine(float u){return FilmMesh::in(u);}
static unsigned texel(unsigned x,unsigned y,unsigned w){
    return (y/8*w/8+x/8)*64+(x&1)+2*(y&1)+2*(x&2)+4*(y&2)+4*(x&4)+8*(y&4);
}
struct Sample { float r,g,b; };
static Sample frame[H*S][W*S];
static uint16_t lcd[W*H];
static inline float endCube(float u){return u*u*u;}
static void advance(F& e){
    float dt=Tick,t=e.time+=dt;
    auto cue=[](float,Fx){};
    auto playAt=[](Fx,Vec3){};
    struct {Vec3 pos;} player{};
    switch(e.film){
#include "film_step.inc"
    default:assert(false);
    }
}
enum Mode {Normal,Shade,Add,TV};
static void triangle(const Vertex* v,Mode mode,float ratio,const F& e,float snow){
    unsigned seed=unsigned(e.time/Tick);
    int nx=int(1024*FilmMesh::unit(seed)),ny=int(512*FilmMesh::unit(seed+421));
    float x[3],y[3];
    for(int k=0;k<3;k++){
        x[k]=S*(128+v[k].x*(ratio/64));
        y[k]=S*(96-v[k].y*((mode==TV?.8f:ratio)/64));
    }
    int left=std::max(0,int(floorf(std::min({x[0],x[1],x[2]}))));
    int top=std::max(0,int(floorf(std::min({y[0],y[1],y[2]}))));
    int right=std::min(S*W,int(ceilf(std::max({x[0],x[1],x[2]}))));
    int bottom=std::min(S*H,int(ceilf(std::max({y[0],y[1],y[2]}))));
    float dx=x[1]-x[0],dy=y[1]-y[0],ex=x[2]-x[0],ey=y[2]-y[0];
    float det=dx*ey-dy*ex;
    if(fabsf(det)<1e-5f)return;
    for(int j=top;j<bottom;j++)for(int i=left;i<right;i++){
        float a=i+.5f-x[0],b=j+.5f-y[0];
        float u=(a*ey-b*ex)/det,w=(b*dx-a*dy)/det,q=1-u-w;
        if(u<0||w<0||q<0)continue;
        float opacity=(q*v[0].a+u*v[1].a+w*v[2].a)/255;
        auto& dst=frame[j][i];
        if(mode==TV){
            int tx=int(1024+(q*v[0].u+u*v[1].u+w*v[2].u)/128)&127;
            int ty=int(128+(q*v[0].v+u*v[1].v+w*v[2].v)/256)&63;
            auto stripe=wave+3*texel(tx,ty,128);
            auto n=noise[texel((nx+i*600/(W*S))&1023,(ny+j*360/(H*S))&511,1024)];
            float gain=(q*v[0].r+u*v[1].r+w*v[2].r)/255;
            bool off=e.film==F::SwitchOff;
            float white=off ? 1-FilmMesh::sq(1-bounded(e.time*2)) : 0;
            if(off)gain*=1-bounded(e.time-1);
            auto channel=[&](float bg,int k){
                float out=bg*(1-snow)+snow*std::min(255.f,n*stripe[k]*(2.f/255));
                return gain*(out+white*(255-out));
            };
            dst={channel(dst.r,2),channel(dst.g,1),channel(dst.b,0)};
        }else if(mode==Shade){
            dst.r*=.6f;dst.g*=.6f;dst.b*=.6f;
        }else{
            float k=mode==Add?1:1-opacity;
            dst.r=k*dst.r+opacity*(q*v[0].r+u*v[1].r+w*v[2].r);
            dst.g=k*dst.g+opacity*(q*v[0].g+u*v[1].g+w*v[2].g);
            dst.b=k*dst.b+opacity*(q*v[0].b+u*v[1].b+w*v[2].b);
        }
    }
}
static void render(const F& e){
    FilmMesh m;
    memset(bitmap,0,sizeof bitmap);
    m.prepare(e,vertices,sizeof vertices/sizeof *vertices,bitmap);
    assert(!m.dropped&&!m.opaque);
    unsigned c=m.clear;
    Sample bg{float(c&255),float(c>>8&255),float(c>>16&255)};
    for(auto& row:frame)std::fill_n(row,S*W,bg);
    float ratio=e.film>=F::Space?.8f:.64f;
    if(m.pixels||m.scatter>0){
        unsigned seed=unsigned(e.time/Tick);
        int nx=int(1024*FilmMesh::unit(seed)),ny=int(512*FilmMesh::unit(seed+421));
        for(int j=0;j<H*S;++j)for(int i=0;i<W*S;++i){
            auto& out=frame[j][i];
            if(m.scatter>0){
                float l=noise[texel((nx+i*400/(W*S))&1023,(ny+j*240/(H*S))&511,1024)];
                float a=.035f*m.scatter;
                out={bg.r+a*(l-bg.r),bg.g+a*(l-bg.g),bg.b+a*(l-bg.b)};
                continue;
            }
            float x=((i+.5f)/S-128)/ratio,y=((j+.5f)/S-96)/ratio;
            int col=m.repeated?int(floorf(256+x*1.28f*e.radius/600))&511:int(200+x);
            int row=m.repeated?int(floorf(128+y*(128.f/120)*e.radius/600))&255:int(120+y);
            unsigned p=bitmap[texel(col,row,512)];
            float a=(p&255)/255.f;
            out={bg.r+a*((p>>24)-bg.r),bg.g+a*(((p>>16)&255)-bg.g),bg.b+a*(((p>>8)&255)-bg.b)};
        }
    }
    if(m.additive)for(unsigned i=0;i<m.count;i+=3)triangle(vertices+i,Shade,ratio,e,0);
    for(unsigned i=0;i<m.count;i+=3)triangle(vertices+i,m.additive?Add:Normal,ratio,e,0);
    if(e.film==F::Dots&&e.time<2){
        float a=sineEase(e.time/2);
        for(auto& row:frame)for(auto& p:row)
            p={15+a*(std::min(p.r,255.f)-15),1+a*(std::min(p.g,255.f)-1),27+a*(std::min(p.b,255.f)-27)};
    }
    if(m.noise>0){
        bool off=e.film==F::SwitchOff;
        FilmScreen::grid(vertices,FilmMesh::unit(unsigned(e.time/Tick)+421),
                         off?1:.425f*m.noise,off?e.time:0);
        for(unsigned i=0;i<FilmScreen::vertices;i+=3)triangle(vertices+i,TV,.64f,e,m.noise);
    }
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
        Sample z{};
        for(int j=0;j<S;j++)for(int k=0;k<S;k++){
            auto& p=frame[S*y+j][S*x+k];z.r+=std::min(255.f,p.r);z.g+=std::min(255.f,p.g);z.b+=std::min(255.f,p.b);
        }
        auto channel=[](float v){return unsigned(v*(31.f/(255*S*S))+.5f);};
        lcd[y*W+x]=32768|channel(z.r)|(channel(z.g)<<5)|(channel(z.b)<<10);
    }
}
int main(int argc,char** argv){
    static_assert(F::CubeZoom-F::GridWait+1==Film::Abstract);
    assert(argc==3);
    FILE* src=fopen(argv[2],"rb");assert(src&&fread(noise,1,sizeof noise,src)==sizeof noise);
    fclose(src);FilmScreen::wave(wave);
    auto file=fopen(argv[1],"wb");assert(file);
    assert(!fseek(file,opening::FilmBytes,SEEK_SET));
    F e{};e.cut(F::GridWait);
    Film film{};
    unsigned count=0;
    for(unsigned shot=0;shot<Film::Shots;shot++){
        if(shot==Film::Abstract){ e=F{};e.cut(F::Space);e.radius=1.25f; }
        auto scene=e.film;
        assert(unsigned(scene)==(shot<Film::Abstract?F::GridWait+shot:F::Space+shot-Film::Abstract));
        film.first[shot]=count;
        do{
            assert(count<Film::Capacity);
            film.offset[count++]=ftell(file);
            render(e);
            alignas(4) static char block[sizeof lcd];
            auto raw=reinterpret_cast<const char*>(lcd);
            int n=LZ4_compress_HC(raw,block+4,sizeof lcd,sizeof block-4,5);
            uint16_t test[W*H];
            if(n>0&&n+4<=int(sizeof block)-512){
                memcpy(block,&n,4);
                assert(packed::decode((uint8_t*)block+4,n,(uint8_t*)test,sizeof test)&&!memcmp(test,lcd,sizeof test));
                unsigned total=(n+515)&~511u;
                memset(block+4+n,0,total-4-n);
                assert(fwrite(block,1,total,file)==total);
            }else assert(fwrite(raw,1,sizeof lcd,file)==sizeof lcd);
            for(unsigned j=0;j<Film::Stride&&scene==e.film;j++)advance(e);
        }while(scene==e.film&&!(scene==F::SwitchOff&&e.time>2.2f));
        printf("Film %d: %u frames, %ld bytes\n",int(scene),count,ftell(file));
        fflush(stdout);
    }
    film.first[Film::Shots]=count;
    film.offset[count]=ftell(file);
    assert(film.offset[count]<116u*1024*1024);
    rewind(file);assert(fwrite(&film,1,sizeof film,file)==sizeof film);fclose(file);
}
