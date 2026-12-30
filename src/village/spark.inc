// An assembly is separate from looking through the glasses. The eight
// wedges use the otherwise idle 3D engine. They are blended over both
// the indexed sky and the bitmap, without dirtying the terrain cache.
struct Spark {
    static inline bool submitted=false,visible=false;
    static void show(){
        if(submitted){
            IO16(0x04000008)=0;
            IO16(0x04000050)=0x2c00;
            IO32(0x04000000)|=0x108;
        }else if(visible){
            IO32(0x04000000)&=~0x108u;
            IO16(0x04000050)=0;
        }
        visible=submitted;submitted=false;
    }
    static void clear(){submitted=false;show();}
    static unsigned pair(int x,int y){return uint16_t(x)|(unsigned(y)<<16);}
    static void draw(const View& view,const View::Basis& cube,float time,float power,int width){
        IO16(0x04000304)=0x820f;
        while(IO32(0x04000600)&(1u<<27)){}
        IO16(0x04000060)=8;
        IO32(0x04000350)=0;IO16(0x04000354)=0x7fff;
        IO32(0x04000580)=0xbfff0000;
        IO32(0x04000440)=1;IO32(0x04000454)=0;
        IO32(0x04000440)=0;IO32(0x04000454)=0;
        IO32(0x040004a8)=0;
        int sx=(512<<10)/width,sy=(4*sx+1)/3;
        auto coord=[&](Vertex2 p){
            return pair(((p.x-2048)*sx+512)>>10,((1536-p.y)*sy+512)>>10);
        };
        // Project the same opaque cube in front of the rays. A single
        // polygon attribute is enough for all three visible faces.
        unsigned v[8];
        for(int i=0;i<8;i++){
            auto p=cube.point(i&1?1:-1,i&2?1:-1,i&4?1:-1);
            v[i]=coord(view.center+p);
        }
        IO32(0x040004a4)=(31<<16)|0xc0;
        IO32(0x04000500)=1;
        for(int i=0;i<3;i++){
            int k=cube.face[i],j=1<<((i+1)%3),l=1<<((i+2)%3);
            IO32(0x04000480)=cube.ink[i]&32767;
            IO32(0x0400048c)=v[k];IO32(0x0400048c)=0xf800;
            IO32(0x04000494)=v[k|j];IO32(0x04000494)=v[k|j|l];IO32(0x04000494)=v[k|l];
        }
        IO32(0x04000504)=0;
        // The polygon engine has per-polygon alpha. A ring per distinct
        // value reproduces the linear fade along each of the eight rays.
        int rings=rounded(22*power);
        if(rings){
            Vertex2 dir[16];
            float radius=width*(.55f-.05f*sinf(5*time))*power*16;
            for(int i=0;i<16;++i){
                float angle=i*float(M_PI/8)-time;
                dir[i]={rounded(radius*sinf(angle)),rounded(radius*cosf(angle))};
            }
            int step=(65536+rings/2)/rings;
            unsigned previous[16];
            for(auto& q:previous)q=coord(view.center);
            IO32(0x04000480)=0x2fff;
            for(int n=1;n<=rings;n++){
                IO32(0x040004a4)=((n+1)<<24)|((rings+1-n)<<16)|0xc0;
                IO32(0x04000500)=1;
                int t=n*step;
                for(int j=0;j<16;j+=2){
                    auto edge=[&](int i){
                        auto d=dir[i];
                        return coord(view.center+Vertex2{(t*d.x+32768)>>16,(t*d.y+32768)>>16});
                    };
                    auto a=edge(j),b=edge(j+1);
                    IO32(0x0400048c)=previous[j];IO32(0x0400048c)=0x0800;
                    IO32(0x04000494)=a;IO32(0x04000494)=b;IO32(0x04000494)=previous[j+1];
                    previous[j]=a;previous[j+1]=b;
                }
                IO32(0x04000504)=0;
            }
        }
        IO32(0x04000540)=0;
        submitted=true;
    }
};
