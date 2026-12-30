// Bake just the fixed starting camera. Source geometry and gameplay stay
// in the user's 3DS workspace. No file on the original project is modified.
#include "paint.hpp"
static void icon(const Room& room,const string& name) {
    auto out=openFile(name,"wb");
    auto word=[&](unsigned x){fputc(x&255,out.get()); fputc((x>>8)&255,out.get());};
    auto dword=[&](unsigned x){word(x);word(x>>16);};
    word(0x4d42); dword(2102); dword(0); dword(1078);
    dword(40); dword(32); dword(32); word(1); word(8); dword(0); dword(1024);
    dword(0); dword(0); dword(256); dword(256);
    int colors[]={0,0x211c38,0x624660,0xf2bc71,0xfffcf4,0x151325};
    for(int i=0;i<256;i++) dword(i<6?colors[i]:0);
    const auto& cel=room.cel(Idle,0);
    for(int y=31;y>=0;y--) for(int x=0;x<32;x++) {
        int edge=min({x,y,31-x,31-y});
        int c=edge==0?0:edge==1?3:y>22?2:1;
        int u=(x-3)/2,v=(y-3)/2;
        if(x>=3&&y>=3&&u<cel.frame.w&&v<cel.frame.h) {
            uint32_t p=gomez.palette[gomez.pixels[cel.offset+v*cel.frame.w+u]];
            if((p&255)>=128 && (p>>24)<=((p>>16)&255)+40) c=(p>>24)>140?4:5;
        }
        fputc(c,out.get());
    }
    require(!ferror(out.get()),"Could not write badge");
}
int main(int argc,char** argv) try {
    require(argc==4,"Usage: house-pack DATA PACK BADGE");
    string dir=argv[1];
    Room room;
    require(gomez.load(argv[1]),"Missing or incompatible gomez.bin");
    auto mesh=openFile(dir+"/room.bin","rb");
    auto atlas=openFile(dir+"/atlas.bin","rb");
    require(room.read(mesh.get()),"Invalid room.bin");
    auto h=room.info;
    require(h.location==House&&h.portals==1&&!room.rotatable()&&!h.climbs&&!h.motions&&
            !h.items&&!h.sprites&&!h.liquid&&!room.shapeCount,"Expected GOMEZ_HOUSE_2D");
    Painter painter(room,mesh.get(),atlas.get());
    Metadata m{};
    m.info=h; m.maxWidth=room.maxWidth; m.minimumY=room.minimumY;
    memcpy(m.views,room.views,sizeof m.views);
    m.door=room.doors[0];
    vector<GomezLibrary::Cel> frames;
    vector<uint8_t> pixels;
    // Keep only opening-room clips, retaining the source indices & times.
    for(Clip c:{Wakeup,Idle,Walk,Run,RunTurn,Jump,Lower,HangBack,Hoist,Teeter,
                IdleLook,IdleSleep,Yawn,LookUp,LookDown,LookLeft,LookRight,
                EnterDoor,ExitDoor,ShimmyBack,Corner,LowerCorner,PullCorner,
                BackToCorner,CornerToBack,HangFront,ShimmyFront,PullFront,FrontToCorner}) {
        m.ranges[c]={unsigned(frames.size()),room.count(c)};
        m.durations[c]=room.length(c);
        for(unsigned j=0;j<room.count(c);j++) {
            auto cel=room.cel(c,j);
            auto first=gomez.pixels.data+cel.offset;
            cel.offset=pixels.size();
            frames.push_back(cel);
            pixels.insert(pixels.end(),first,first+cel.frame.w*cel.frame.h);
        }
    }
    m.celCount=frames.size();
    for(unsigned i=0;i<256;++i) {
        uint32_t p=gomez.palette[i];
        int r=p>>24,g=(p>>16)&255,b=(p>>8)&255;
        if((p&255)>=128 && r<=g+40) m.palette[i]=rgb(r,g,b);
    }
    auto file=openFile(argv[2],"wb");
    auto put=[&](const auto* data,size_t n) {
        require(fwrite(data,sizeof(*data),n,file.get())==n,"Failed to write pack");
    };
    for(int scale:scales) {painter.draw(scale);put(painter.canvas.data(),Area);}
    put(&m,1); put(room.platforms.data,h.platforms); put(frames.data(),frames.size());
    put(pixels.data(),pixels.size());
    require(!fflush(file.get()),"Failed to flush pack");
    icon(room,argv[3]);
    printf("House: %u triangles, %u supports in view, %u frames, %ld bytes\n",
           h.indices/3,room.views[room.side].count,m.celCount,ftell(file.get()));
} catch(const exception& e) {fprintf(stderr,"%s\n",e.what());return 1;}
