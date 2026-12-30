#pragma once
#include "streams.hpp"

#ifdef FEZ_FULL
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
namespace campaign {
// The world is paused in glasses mode. Share each visible cel across
// all of its planes, and tile it vertically in hardware. A 40-block
// stream therefore takes a single quad and one or two texture slots.
struct StreamSet {
    struct Quad {
        int16_t x,z,top,bottom,dx,dz;
        uint16_t texture,rows;
        enum Style : uint16_t { Front,Double,Spray } style;
        // The donor tests a plane's normal against the current view
        // direction, including when a trickle is beside the player.
        // Leave the two crossed splash planes independent of the stream.
        bool faces(int c,int s)const{
            if(style==Spray)return true;
            int facing=dx?(dx>0?c:-c):(dz>0?-s:s);
            return facing>4||(style==Double&&facing< -4);
        }
    };
    struct Texture {
        uint16_t frame,slot;
        uint8_t u,width,height;
    };
    struct Image {
        Pixel palette[16];
        uint32_t texels[128];
    };
    static constexpr unsigned Max=128;
    Quad quads[Max];
    Texture textures[Max];
    unsigned count,active,first;

    void load(const Game& g,const int* eye,unsigned limit){
        count=active=0;first=limit;
        auto& r=g.room();
        for(unsigned j=0;j<r.info.sprites;j++){
            if(!Stream::tiled(r,r.sprites[j]))continue;
            Stream::each(g,j,[&](const Stream& p){
                int x=int(p.x*256)-eye[0]*16,z=int(p.z*256)-eye[2]*16;
                int top=int(p.top*256)-eye[1]*16,bottom=int(p.bottom*256)-eye[1]*16;
                if(x<=-32000||x>=32000||z<=-32000||z>=32000||
                   top<=-32000||bottom>=32000)return;
                if(count>=Max||top>=32768||bottom< -32768)fault(13);
                unsigned id=0;
                while(id<active&&textures[id].frame!=p.frame)++id;
                if(id==active){
                    const auto& f=r.frames[p.frame];
                    unsigned wx=f.w<=8?0:f.w<=16?1:2,hy=f.h==8?0:f.h==16?1:2;
                    unsigned slots=((8u<<wx)*(8u<<hy)+255)/256;
                    if(first<slots||f.w>32||f.h!=(8u<<hy))fault(13);
                    first-=slots;
                    textures[active++]={uint16_t(p.frame),uint16_t(first),
                                        uint8_t(f.w),uint8_t(wx),uint8_t(hy)};
                }
                int half=int(p.width*128);
                quads[count++]={int16_t(x),int16_t(z),int16_t(top),int16_t(bottom),
                                int16_t(half*p.rightX()),int16_t(half*p.rightZ()),uint16_t(id),
                                uint16_t(p.repeat?top-bottom:r.frames[p.frame].h*16),
                                p.splash?Quad::Spray:p.twoSided?Quad::Double:Quad::Front};
            });
        }
    }

    static void pack(const Room& r,const Texture& tex,Pixel* temp,Image& image){
        Stream sample{};
        sample.frame=tex.frame;
        auto* src=sample.data(r,temp);
        unsigned w=8u<<tex.width,h=8u<<tex.height,used=1;
        image.palette[0]=0;
        for(unsigned y=0;y<h;y++)for(unsigned x0=0;x0<w;x0+=8){
            uint32_t word=0;
            for(unsigned k=0;k<8;k++){
                if(x0+k>=tex.u)break;
                Pixel ink=*src++;
                unsigned n=0;
                while(n<used&&image.palette[n]!=ink)++n;
                if(n==16)fault(13);
                if(n==used)image.palette[used++]=ink;
                word|=n<<(4*k);
            }
            image.texels[(y*w+x0)/8]=word;
        }
        while(used<16)image.palette[used++]=0;
    }
#ifdef FEZ_FULL
    void upload(const Room& r,Pixel* temp)const{
        IO8(0x04000243)=0x80;IO8(0x04000244)=0x80;
        Image image;
        for(unsigned i=0;i<active;i++){
            const auto& tex=textures[i];
            pack(r,tex,temp,image);
            unsigned at=0x06860000+(tex.slot-1024)*128;
            for(unsigned j=0;j<(8u<<(tex.width+tex.height));j++)
                IO32(at+4*j)=image.texels[j];
            for(unsigned j=0;j<16;j++)
                IO16(0x06880000+tex.slot*32+2*j)=image.palette[j];
        }
        IO8(0x04000243)=0x8b;IO8(0x04000244)=0x83;
    }
    void render(int c,int s)const{
        for(unsigned j=0;j<count;j++){
            const auto& p=quads[j];
            if(!p.faces(c,s))continue;
            const auto& tex=textures[p.texture];
            IO32(0x040004a8)=(tex.slot<<4)|(1<<17)|(tex.width<<20)|(tex.height<<23)|
                              (3<<26)|(1<<29);
            IO32(0x040004ac)=tex.slot*2;
            IO32(0x04000500)=1;
            for(int i=0;i<4;i++){
                int sign=i==1||i==2?1:-1;
                int u=sign>0?tex.u*16-1:1;
                int v=i<2?1:p.rows-1;
                IO32(0x04000488)=unsigned(u)|(unsigned(v)<<16);
                IO32(0x0400048c)=uint16_t(p.x+sign*p.dx)|(unsigned(i<2?p.top:p.bottom)<<16);
                IO32(0x0400048c)=uint16_t(p.z+sign*p.dz);
            }
            IO32(0x04000504)=0;
        }
    }
#endif
};
}
#ifdef FEZ_FULL
#pragma GCC pop_options
#endif
