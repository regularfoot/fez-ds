// Apply the 32x32 glow as coloured spans. Both halves of a wrapped
// scanline stay contiguous. Invalidate touched tiles once per span.
// Do not duplicate the large raster loop for individual constant colours.
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((noinline,noclone))
#else
__attribute__((noinline))
#endif
void lightLayer(int cx,int cy,int size,int gain,const Pixel* image,
                                         const volatile uint8_t* sky,const Pixel* palette){
    if(size<2||!gain)return;
    int x0=cx-size/2,y0=cy-size/2;
    int leftEdge=x0>0?x0:0,rightEdge=x0+size<256?x0+size:256;
    int first=y0>0?y0:0,end=y0+size<192?y0+size:192;
    if(leftEdge>=rightEdge||first>=end)return;
    int step=(32<<16)/size;
    int cols[33];
    int p=leftEdge,k=(p-x0)*step+step/2;
    for(int col=0;col<=32;col++){
        while(p<rightEdge&&(k>>16)<col){p++;k+=step;}
        cols[col]=p;
    }
    for(int y=first;y<end;){
        int line=((y-y0)*step+step/2)>>16,bottom=y+1;
        while(bottom<end&&(((bottom-y0)*step+step/2)>>16)==line)++bottom;
        auto src=image+line*32;
        // A whole row of the scaled sprite uses the same texel runs.
        int a=rightEdge,b=leftEdge;
        Pixel tint[256];
        for(int i=leftEdge;i<rightEdge;i++)tint[i]=0;
        for(int i=0;i<32;i++){
            int l=cols[i],r=cols[i+1];
            if(l==r||!src[i])continue;
            Pixel c=projection::fade(src[i],gain);
            if(!c)continue;
            if(l<a)a=l;
            b=r;
            for(int j=l;j<r;j++)tint[j]=c;
        }
        for(;y<bottom;y++){
            auto row=ring+((top+y)&255)*256;
            auto back=sky?sky+y*256:nullptr;
            for(int x=a;x<b;){
                int column=(left+x)&255;
                int stop=x+256-column;if(stop>b)stop=b;
                auto dst=row+column;
                unsigned ty=((top+y)&255)>>3;
                unsigned mask=(~0u<<(column>>3))&(~0u>>(31-((column+stop-x-1)>>3)));
                unsigned fresh=mask&~damage[ty];
                dirty[ty]|=mask;damage[ty]|=mask;
                while(fresh){cache[ty*32+__builtin_ctz(fresh)]=~0u;fresh&=fresh-1;}
                for(;x<stop;x++,dst++){
                    Pixel ink=tint[x];if(!ink)continue;
                    Pixel bg=*dst;
                    if(!bg&&back)bg=palette[back[x]];
                    *dst=projection::add(bg,ink);
                }
            }
        }
    }
}
// Round once after subtracting the camera. Two separately rounded world
// coordinates can make a stationary Dot wobble a pixel as the view slides.
static projection::Point dotScreen(const Travel& g){
    float x=g.room().across(g.dot)-g.room().across(g.cameraPos);
    return {128+projection::nearest(Unit*x),96+projection::nearest(Unit*(g.cameraPos.y-g.dot.y))};
}
void companion(const Travel& g,const SkyPage* sky){
    auto center=dotScreen(g);
    int cx=center.x,cy=center.y;
    const Pixel* card=nullptr;
    float size=g.dotSize,spin=g.dotSpin,yaw=g.dotYaw;
#ifdef FEZ_LAUNCHER
    if(!g.dotScene()){
        const auto& d=g.preview;
        size=d.scale;spin=d.time;yaw=0;
        cx=g.basis().x(d.center)-left;cy=row(d.center.y)-top;
        if(d.active())card=cards::postcard(d.node<0?unsigned(cards::DoorKey):cards::Local+d.node);
    }
#endif
    if(g.scene==Travel::Return)size*=bounded(1-g.age*Tick/.65f);
    if(size<=0)return;
    const auto back=sky&&g.outside?reinterpret_cast<volatile const uint8_t*>(0x06020000+sky->page*65536):nullptr;
    auto palette=sky?sky->palette:nullptr;
    float base=.675f*size+.325f;
    lightLayer(cx,cy,projection::nearest(128*size),14,projection::halo,back,palette);
    lightLayer(cx,cy,projection::nearest(32*base*sqrtf(2*base)),projection::nearest(2*size+4.5f),
               projection::rainbow,back,palette);
    // Temporary spans use the gap between the outdoor data and the mill.
    constexpr unsigned start=MillBase-sizeof(projection::FaceRows);
    auto scratch=g.pack.field.bytes<=start?bank->at<projection::FaceRows>(start):nullptr;
    projection::companion<true,true>({cx,cy},g.dotLight,g.clock*Tick,spin,yaw,size,16,1,
        [&](int x,int y){
            Pixel pixel=ring[((y+top)&255)*256+((x+left)&255)];
            return !pixel&&back?palette[back[y*256+x]]:pixel;
        },[&](int x,int y,Pixel c){plot(x+left,y+top,c);},scratch,card);
}
void key(const Travel& game){
    auto p=game.floating(game.pack.keys[0]);
    int x=game.basis().x(p)-12,y=row(p.y)-12,z=game.basis().depth(p);
    if(x+24<=left||x>=left+256||y+24<=top||y>=top+192)return;
    auto src=game.pack.get<Pixel>(game.pack.script.keyFrames)+((game.clock*5674u>>15)&31)*24*24;
    for(int j=0;j<24;j++)for(int i=0;i<24;i++,src++){
        if(!*src||unsigned(x+i-left)>=256||unsigned(y+j-top)>=192)continue;
        if(z+2>=depth(game.pack,x+i,y+j))plot(x+i,y+j,*src);
    }
}
void mail(const Travel& game){
    auto p=game.capsule();
    auto src=game.pack.get<Pixel>(game.pack.script.capsule);
    int x=game.basis().x(p)-8,y=row(p.y)-8;
    for(int j=0;j<16;j++)for(int i=0;i<16;i++){
        if(unsigned(x+i-left)>=256||unsigned(y+j-top)>=192)continue;
        auto c=src[j*16+i];
        if(c)plot(x+i,y+j,c);
    }
}
void platforms(const Travel& game){
    for(int k=0;k<4;k++){
        auto& v=game.art().lifts[k][angle];
        int x=v.left,y=v.top-int(game.world.offsets[k+1]*16+.5f);
        if(!v.w||x+v.w<=left||x>=left+256||y+v.h<=top||y>=top+192)continue;
        // The tower uses only 168 KiB of the shared decompression buffer.
        game.art().load(v.image,*bank,200*1024);
        auto src=bank->bytes+200*1024;
        for(int j=0;j<v.h;j++)for(int i=0;i<v.w;i++,src+=3){
            if(!src[2]||unsigned(x+i-left)>=256||unsigned(y+j-top)>=192)continue;
            if((int(src[2])-128)*4>=depth(game.pack,x+i,y+j))
                plot(x+i,y+j,shade(src[0]|(src[1]<<8),night));
        }
    }
}
