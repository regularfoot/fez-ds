// Render the supplied logo animations and the solid title mesh into
// independently seekable frames. No captured console footage is needed.
#include "panel.hpp"
#include "title_ds.hpp"
#include "opening.hpp"
#include "counter_art.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include <cstring>
#include <initializer_list>
using namespace fez;
static Panel ui;
static Flow flow;
static uint32_t logo[512*256],labels[512*256];
static uint16_t lcd[256*192];
static unsigned rgb(int r,int g,int b){return (r<<16)|(g<<8)|b;}
static uint16_t pixel(unsigned c){return 32768|((c>>19)&31)|((c>>6)&992)|((c<<7)&31744);}
static unsigned over(unsigned c,unsigned fg,float t){
    t=bounded(t);
    auto m=[&](int k){int a=(c>>k)&255,b=(fg>>k)&255;return int(a+(b-a)*t+.5f);};
    return rgb(m(16),m(8),m(0));
}
static void splash(Screen s,float t){
    flow.screen=s;flow.time=t;
    ui.emblem(logo,flow);ui.splash(labels,flow);
    float fade=s==Screen::Polytron?(t-3)*4:s==Screen::Trapdoor?fmaxf(1-8*t,(t-1.625f)*4):0;
    float in=bounded(2*t-.5f),out=bounded(2*(t-2)),rest=1-bounded(4*(t-1.5f));
    float a=s==Screen::Polytron?1-rest*rest:s==Screen::Trixel?in*in*(1-out*out):1;
    for(int y=0;y<192;y++)for(int x=0;x<256;x++){
        int r=0,g=0,b=0;
        for(int j=0;j<4;j++)for(int i=0;i<4;i++){
            int u=(8*x+2*i+1)*25/128,v=((8*y+2*j+1)*25/128)-30;
            if(v<0||v>=240){r+=255;g+=255;b+=255;continue;}
            unsigned at=Canvas::offset(u,v),p=logo[at],q=labels[at];
            unsigned c=over(0xffffff,p>>8,(p&255)/255.f);
            c=over(c,q>>8,a*(q&255)/255.f);
            r+=c>>16;g+=(c>>8)&255;b+=c&255;
        }
        lcd[y*256+x]=pixel(over(rgb(r/16,g/16,b/16),0xffffff,fade));
    }
}
constexpr int Scale=4,W=256*Scale,H=192*Scale;
static uint32_t color[W*H];
static uint8_t solid[W*H];
struct Point {float x,y,a;};
static void triangle(Point a,Point b,Point c,unsigned face,unsigned ink){
    float dx=b.x-a.x,dy=b.y-a.y,ex=c.x-a.x,ey=c.y-a.y;
    float det=dx*ey-dy*ex;
    if(fabsf(det)<.001f)return;
    int x0=std::max(0,int(floorf(std::min({a.x,b.x,c.x}))));
    int y0=std::max(0,int(floorf(std::min({a.y,b.y,c.y}))));
    int x1=std::min(W,int(ceilf(std::max({a.x,b.x,c.x}))));
    int y1=std::min(H,int(ceilf(std::max({a.y,b.y,c.y}))));
    for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){
        float sx=x+.5f-a.x,sy=y+.5f-a.y;
        float u=(sx*ey-sy*ex)/det,v=(sy*dx-sx*dy)/det;
        if(u<-.00001f||v<-.00001f||u+v>1.00001f)continue;
        int k=y*W+x;
        if(!face){solid[k]=1;color[k]&=ink;}
        else if(face==1&&solid[k])color[k]=ink;
        else if(face==2)color[k]=over(color[k],0xffffff,(a.a+u*(b.a-a.a)+v*(c.a-a.a))/255);
    }
}
// The DS square shares the front plane of the Z. The black letterforms
// meet the frame and share one edge, drawn once at the normal FEZ width.
static void badge(TitleMesh& m){
    constexpr float side=2.375f;
    struct XY {float x,y;};
    auto p=[](XY a){return Vec3{6.f+side*a.x,2.f-side*a.y,.5f};};
    m.face(p({0,0}),p({1,0}),p({1,1}),p({0,1}));
    auto path=[&](std::initializer_list<XY> points){
        auto prev=points.begin();
        for(auto next=prev+1;next!=points.end();++next,++prev)
            m.wire(p(*prev),p(*next));
    };
    constexpr float joint=.505f,h=.19f,step=.07f;
    path({{0,0},{1,0},{1,1},{0,1},{0,0}});
    path({{joint,0},{joint,1}});
    // D. Snap the upright stems to LCD pixel centres in the idle pose.
    constexpr float left=.151f,right=.329f;
    path({{.4f,0},{.4f,.1f},{joint,.1f}});
    path({{.4f,1},{.4f,.9f},{joint,.9f}});
    path({{left,h},{right-step,h},{right-step,h+step},{right,h+step},
          {right,1-h-step},{right-step,1-h-step},{right-step,1-h},{left,1-h},{left,h}});
    // S. The stepped terminals and the counter of the D have the same inset.
    constexpr float inner=.684f,outer=.826f;
    path({{1,h+step},{outer,h+step},{outer,h},{inner,h},{inner,.5f-h/2},{1,.5f-h/2}});
    path({{joint,1-h-step},{inner,1-h-step},{inner,1-h},{outer,1-h},
          {outer,.5f+h/2},{joint,.5f+h/2}});
}
static void title(float t,int pulse=-1,float travel=-1){
    static Vertex vertices[StarField::MaxQuads*4];
    TitleAnimation animation;
    for(int k=0;k<=pulse;k++){animation.wait=0;animation.tick(.05f,0,true);}
    TitleMesh m;m.prepare(vertices,t,&animation,travel);
    assert(!m.dropped);
    memset(solid,m.flight?1:0,sizeof solid);std::fill_n(color,W*H,m.flight?0:0xffffff);
    unsigned channel=0;
    auto draw=[&](unsigned begin,unsigned end,unsigned pass){
        for(unsigned j=begin;j<end;j++){
            auto q=vertices+4*j;
            Point p[4];
            for(int i=0;i<4;i++){
                auto& v=q[i];float x=v.x/64.f,y=v.y/64.f;
                if(!pass){auto z=m.views[channel].project({x,y,v.z/64.f});x=z.x;y=z.y;}
                p[i]={(128+x*.70f)*Scale,(96-y*.70f)*Scale,float(v.a)};
            }
            auto c=rgb(q->r,q->g,q->b);
            if(!pass&&m.layers==3)c=0xffffff^(255u<<8*channel);
            triangle(p[0],p[1],p[2],pass,c);triangle(p[2],p[1],p[3],pass,c);
        }
    };
    unsigned end=m.count;
    if(m.layers){
        badge(m);
        // Keep the same line profile as FEZ. A small lift in coverage
        // keeps the fine monogram visible after the 5-bit LCD conversion.
        for(unsigned j=(end+1)*4;j<m.count*4;++j)
            if(vertices[j].a)vertices[j].a=164;
    }
    assert(!m.dropped);
    for(channel=0;channel<m.layers;channel++){
        draw(0,m.fill,0);
        draw(end,end+1,0);
    }
    draw(m.wireEnd,end,1);draw(m.fill,m.wireEnd,2);
    if(m.layers)draw(end+1,m.count,2);
    for(int y=0;y<192;y++)for(int x=0;x<256;x++){
        unsigned r=0,g=0,b=0;
        for(int j=0;j<Scale;j++)for(int i=0;i<Scale;i++){
            unsigned c=color[(y*Scale+j)*W+x*Scale+i];r+=c>>16;g+=(c>>8)&255;b+=c&255;
        }
        lcd[256*y+x]=pixel(rgb(r/16,g/16,b/16));
    }
}
int main(int argc,char** argv){
    assert(argc==4);
    static unsigned char boot[360][512][4];
    FILE* raw=fopen(argv[3],"rb");assert(raw&&fread(boot,1,sizeof boot,raw)==sizeof boot);fclose(raw);
    FILE* f=fopen(argv[1],"rb");assert(f&&ui.read(f));fclose(f);
    using namespace opening;
    static opening::Header h;h.magic=Code;h.lines=ui.creditCount;
    for(unsigned i=0;i<h.lines;i++)memcpy(h.credits+i,ui.credits.data+i,sizeof(opening::Header::Credit));
    for(unsigned i=0;i<2;i++){
        auto& p=ui.picture(i?Art::Anti:Art::Cube);
        for(unsigned k=0;k<256;k++){
            unsigned c=counterArt::sample(p,k%16,k/16,8,2);
            h.icons[i][k]=(c&255)?pixel(c>>8):0;
        }
    }
    auto file=fopen(argv[2],"wb");assert(file);fseek(file,Directory,SEEK_SET);
    std::vector<uint16_t> previous;
    for(unsigned i=0;i<Total;i++){
        if(i<Trap)splash(Screen::Polytron,i/20.f);
        else if(i==Trap)splash(Screen::Trapdoor,.5f);
        else if(i<Notice)splash(Screen::Trixel,(i-Trixel)/20.f);
        else if(i==Notice)std::fill_n(lcd,256*192,0xffff); // Text is loaded in the selected language.
        else if(i<opening::Sky)title((i-Title)/20.f);
        else if(i>=Journey){
            flow.time=(i-Journey)/20.f;
            title(0,-1,flow.starTravel());
        }else if(i>=LogoIdle)title(0);
        else if(i>=Pulse)title(0,i-Pulse);
        else if(i>=Diagnostics){
            // Preserve all rows, with room for the laser check at the right.
            std::fill_n(lcd,256*192,32768);
            for(unsigned y=0;y<180;y++)for(unsigned x=0;x<256;x++){
                int c[3]={};
                for(int j=0;j<2;j++)for(int k=0;k<2;k++){
                    auto* a=boot[y*2+j][x*2+k];
                    for(int l=0;l<3;l++)c[l]+=a[l]*a[3];
                }
                lcd[(6+y)*256+x]=pixel(rgb(c[0]/1020,c[1]/1020,c[2]/1020));
            }
            if(i==Check){
                auto& p=ui.picture(Art::Laser);
                for(int y=0;y<54;y++)for(int x=0;x<54;x++){
                    auto c=p.color(x*p.w/54,y*p.h/54);
                    if(c&128)lcd[(y+31)*256+x+198]=pixel(c>>8);
                }
            }
        }else{
            auto& p=ui.picture(Art::Stars);
            for(unsigned k=0;k<256*192;k++)lcd[k]=pixel(p.color((k%256)*p.w/256,(k/256)*p.h/192)>>8);
        }
        std::vector<uint16_t> data;
        for(unsigned k=0;k<256*192;){
            unsigned n=1;
            while(k+n<256*192&&lcd[k+n]==lcd[k]&&n<32767)n++;
            if(n>1)data.push_back(n);
            data.push_back(lcd[k]);k+=n;
        }
        data.resize((data.size()+255)&~255u);
        assert(data.size()*2<=MaxFrame);
        uint16_t test[256*192];
        assert(unpack(data.data(),data.size(),test)&&!memcmp(test,lcd,sizeof test));
        if(previous==data)h.offset[i]=h.offset[i-1];
        else{
            h.offset[i]=ftell(file);
            assert(fwrite(data.data(),2,data.size(),file)==data.size());
        }
        previous=data;
    }
    h.offset[Total]=ftell(file);
    rewind(file);assert(fwrite(&h,sizeof h,1,file)==1);fclose(file);
    printf("%d opening frames, %u credit lines, %u bytes\n",Total,h.lines,h.offset[Total]);
}
