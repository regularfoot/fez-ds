    // Per scanline the 24 translucent quads have at most 48 edges.
    // Keep x in eighths of a pixel. Edges shared by several faces use
    // the same projection, so they cannot double-darken a seam.
    struct LightRow {
        unsigned initial,n;
        uint16_t at[48];
        void edge(unsigned pos,unsigned color){
            unsigned value=(pos<<5)|color,j=n++;
            while(j&&at[j-1]>value){at[j]=at[j-1];--j;}
            at[j]=value;
        }
    };
    static Pixel edgeMix(Pixel a,Pixel b,unsigned f){
        unsigned rb=(a&31775)*f+(b&31775)*(8-f)+4100;
        unsigned g=(a&992)*f+(b&992)*(8-f)+128;
        return 32768|((rb>>3)&31775)|((g>>3)&992);
    }
    struct Radiance {
        int step,x0,y0;
        const Pixel* data;
        unsigned gain;
        Radiance(int u,int v,int size,int gain,const Pixel* p):
            step(size>0?(32<<16)/size:0),x0(u-size/2),y0(v-size/2),data(p),gain(gain){}
        Pixel sample(int x,int y)const{
            unsigned a=((x-x0)*step+step/2)>>16,b=((y-y0)*step+step/2)>>16;
            return a<32&&b<32?projection::fade(data[b*32+a],gain):0;
        }
    };
    // Keep a pair of carry bits between channels. Each of the face,
    // scenery and glow terms is at most 31. Adding 32 sets bit 6 iff
    // the combined term would overflow RGB555 (max 3*31+32 = 125).
    static constexpr unsigned White=1|(1<<10)|(1<<17);
    static Pixel bloom(unsigned light){
        unsigned clamp=((light+White*32)&(White*64))>>1;
        light|=clamp-(clamp>>5);
        return 32768|(light&31775)|((light>>12)&992);
    }
    static unsigned tint(Pixel p,Pixel base,unsigned lamp,const uint8_t* lut){
        Pixel c=base?projection::add(p,base):p;
        return lamp+lut[c&31]+(lut[(c>>5)&31]<<17)+(lut[(c>>10)&31]<<10);
    }
    static bool lightEdges(LightRow* rows,const projection::Point* q,
                           const unsigned* inks,unsigned* ink){
        using namespace projection;
        for(unsigned i=0;i<192;i++)rows[i].n=rows[i].initial=0;
        // A projected hypercube has only 32 edges, each shared by
        // three faces. Add their signed colours first, then walk each
        // edge once. Index by the changing bit and the other 3 bits.
        auto indexOf=[](unsigned a,unsigned b){
            unsigned axis=a^b;
            return (axis==1?0u:axis==2?8u:axis==4?16u:24u)+
                    (a&(axis-1))+((a&~(axis*2-1))>>1);
        };
        bool convex=true;
        for(unsigned j=0;j<6;++j){
            unsigned packed=inks[j];
            for(unsigned k:dotFaces[j]){
                int low=0,high=0;
                for(unsigned i=0;i<4;i++){
                    Point a=q[k&15],b=q[(k>>4)&15],c=q[(k>>8)&15];
                    int turn=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
                    if(turn<low)low=turn;
                    if(turn>high)high=turn;
                    k=(k>>4)|((k&15)<<12);
                }
                if(low&&high)convex=false;
                if(!low&&!high)continue;
                for(unsigned i=0;i<4;i++){
                    unsigned a=k&15,b=(k>>4)&15;
                    ink[indexOf(a,b)]+=((q[b].y>q[a].y)==(low<0))?packed:0u-packed;
                    k=(k>>4)|((k&15)<<12);
                }
            }
        }
        if(convex){
            unsigned slot=0;
            for(unsigned axis=1;axis<16;axis*=2)for(unsigned i=0;i<16;++i){
                if(i&axis)continue;
                unsigned id=slot++,delta=ink[id];
                Point a=q[i],b=q[i|axis];
                if(a.y>b.y){auto t=a;a=b;b=t;}
                int first=a.y<0?0:a.y,end=b.y>192?192:b.y;
                if(!delta||first>=end)continue;
                int dx=(b.x-a.x)*4096/(b.y-a.y);
                int t=a.x*4096+(first-a.y)*dx+dx/2+2048;
                for(int y=first;y<end;y++,t+=dx){
                    int x=t>>12;
                    if(x<=0)rows[y].initial+=delta;
                    else if(x<2048)rows[y].edge(x,id);
                }
            }
        }else{
            // Rounding near edge-on can fold a thin quad. Its original
            // min/max coverage remains well-defined even in that case.
            for(unsigned j=0;j<6;++j){
                ink[j]=inks[j];ink[j+8]=0u-inks[j];
                for(unsigned k:dotFaces[j]){
                    Outline poly;
                    poly.scan(q[k&15],q[(k>>4)&15],q[(k>>8)&15],q[k>>12]);
                    for(int y=poly.lo;y<poly.hi;y++){
                        int l=poly.l[y],r=poly.r[y];
                        if(r<=0||l>=2048||l>=r)continue;
                        auto& row=rows[y];
                        if(l<=0)row.initial+=inks[j];
                        else row.edge(l,j);
                        if(r<2048)row.edge(r,j+8);
                    }
                }
            }
        }
        return convex;
    }
    __attribute__((noinline)) void lightField(const Game& g,float size,float alpha,int cx,int cy,int glow,int gain,unsigned dark){
        using namespace projection;
        static_assert(192*sizeof(LightRow)<=sizeof sprite);
        gemFrame=~0u;
        auto rows=reinterpret_cast<LightRow*>(sprite);
        unsigned ink[32]{},inks[6];
        float pitch=sceneScale/64.f;
        int u=sceneX(g.dot()),v=sceneY(g.dot());
        DotShape shape(g.ritual.dotAngle,0,size*pitch);
        Point p[16],q[16];
        for(unsigned i=0;i<16;++i){
            auto a=shape.corner(i);
            p[i]={u+nearest(a.x),v-nearest(a.y)};
            q[i]={u*8+nearest(a.x*8),p[i].y};
        }
        for(unsigned j=0;j<6;++j){
            Pixel c=hue(g.dotLight.hue+j,.2625f*alpha);
            unsigned packed=0x1000000|(c&31)|((c&992)<<3)|((c&31744)<<6);
            inks[j]=packed;
        }
        lightEdges(rows,q,inks,ink);
        float base=.675f*size+.325f;
        Radiance rim(u,v,nearest(pitch*(base+(2*base*sqrtf(2*base)-base)*alpha)),
                     nearest(8*(.25f*size+.5625f)*bounded(alpha*2)),rainbow);
        // Sample the radial profile of the same glow texture continuously.
        // A squared-radius table avoids 49152 square roots per frame.
        unsigned radius[32]{},extent[32]{};
        for(unsigned i=0,k=31;i<256&&k;i++){
            unsigned h=i>>4,f=i&15;
            auto sample=halo+16*32+16+h;
            unsigned lum=((*sample&31)*(16-f)+(h==15?0:(sample[1]&31)*f))*gain;
            // Scale before squaring. At full flash glow is over 256
            // pixels across and (glow * i)^2 overflows a 32-bit word.
            unsigned r=(unsigned(glow)*i+4)>>3;
            while(k>((lum+256)>>9))radius[k--]=(r*r+2048)>>12;
        }
        // The middle ten texels of the rainbow contain no light.
        // On fully expanded faces the whole LCD is inside this hole.
        int reach=128+magnitude(u-128);
        if(96+magnitude(v-96)>reach)reach=96+magnitude(v-96);
        bool hasRim=(reach+2)*rim.step>=5*65536;
        int shade=32-nearest(8*alpha);
        uint8_t dim[25][32];
        for(int k=0;k<32;k++){
            dim[0][k]=k;
            for(int j=1;j<=24;j++)dim[j][k]=dim[j-1][k]*shade>>5;
        }
        for(int y=0;y<192;y++){
            auto& row=rows[y];
            unsigned sum=row.initial,index=0;
            auto line=pixels+y*256;
            // Each brightness boundary is a circle. Advance its two
            // intersections monotonically on either side of the centre.
            unsigned stops[65],n=0,dy=(y-cy)*(y-cy);
            for(unsigned k=1;k<32&&radius[k]>dy;k++){
                unsigned r=extent[k],remain=radius[k]-dy;
                while((r+1)*(r+1)<remain)++r;
                while(r*r>=remain)--r;
                extent[k]=r;
                int left=cx-int(r),right=cx+int(r)+1;
                stops[n++]=unsigned(left>0?left*32:0)|k;
                stops[64-k]=unsigned(right>0?right*32:0)|(k-1);
            }
            unsigned l=0,h=0;
            // At most 31 pairs, in order from the darker side down
            // to the centre and back. A stop beyond the LCD is inert.
            for(unsigned k=64-n;k<64;k++)stops[n++]=stops[k];
            stops[n]=257*32;
            auto at=[&](){return index<row.n?unsigned(row.at[index]):65536u;};
            unsigned x=0,paintEnd=0;
            Pixel baseInk=0,rimInk=0;
            while(x<256){
                unsigned old=sum,frac=0,next=at();
                if((next>>8)==x){
                    frac=(next>>5)&7;
                    do{sum+=ink[next&31];++index;next=at();}while((next>>8)==x);
                }
                unsigned end=next>>8;
                auto color=[](unsigned w){
                    unsigned a=w&255,b=(w>>8)&255,c=(w>>16)&255;
                    return (a>31?31:a)|((b>31?31:b)<<17)|((c>31?31:c)<<10);
                };
                unsigned layer=color(sum);
                auto lut=dim[sum>>24];
                while(x<end){
                    // The sky can cover the entire row with one colour.
                    // Discover its end once, independent of the many
                    // face edges and glow stops crossing it.
                    if(x>=paintEnd){
                        unsigned bg=line[x],pair=bg|(bg<<16);
                        baseInk=dark?projection::fade(bg,32-dark):bg;
                        rimInk=hasRim?rim.sample((x&~3)+2,y):0;
                        unsigned limit=hasRim?(x|3)+1:256;
                        unsigned i=x+1;
                        if(i<limit&&(i&1)&&line[i]==bg)++i;
                        if(!(i&1))while(i+8<=limit){
                            auto w=reinterpret_cast<const unsigned*>(line+i);
                            if(w[0]!=pair||w[1]!=pair||w[2]!=pair||w[3]!=pair)break;
                            i+=8;
                        }
                        while(i<limit&&line[i]==bg)++i;
                        paintEnd=i;
                    }
                    unsigned shaded=tint(baseInk,rimInk,layer,lut);
                    unsigned limit=paintEnd<end?paintEnd:end;
                    if(frac){
                        while((stops[l]>>5)<=x)h=White*(stops[l++]&31);
                        unsigned prev=tint(baseInk,rimInk,color(old),dim[old>>24]);
                        line[x++]=edgeMix(bloom(prev+h),bloom(shaded+h),frac);
                        frac=0;
                    }
                    while(x<limit){
                        while((stops[l]>>5)<=x)h=White*(stops[l++]&31);
                        unsigned to=stops[l]>>5;
                        if(to>limit)to=limit;
                        Pixel c=bloom(shaded+h);
                        unsigned both=c|(unsigned(c)<<16);
                        if(x&1)line[x++]=c;
                        while(x+8<=to){
                            auto w=reinterpret_cast<unsigned*>(line+x);
                            w[0]=w[1]=w[2]=w[3]=both;x+=8;
                        }
                        while(x+2<=to){
                            *reinterpret_cast<unsigned*>(line+x)=both;x+=2;
                        }
                        if(x<to)line[x++]=c;
                    }
                }
            }
        }
        float f=.5f+.5f*sinf(g.clock*2);
        Pixel outline=hue(g.dotLight.hue,.175f*alpha*f*f*f);
        if(outline)for(int bit=1;bit<16;bit*=2)for(int i=0;i<16;i++)if(!(i&bit))
            projection::line(p[i],p[i|bit],[&](int x,int y){
                auto& dest=pixels[y*256+x];dest=projection::add(dest,outline);
            });
    }

    void companion(const Game& g,Vec3 center,float spin,float yaw,float size,float opacity=1){
        // Both scratch buffers are used between item cels, never
        // concurrently. A large face pass invalidates the last cel.
        static_assert(sizeof dotRows<=sizeof sprite);
        if(size*sceneScale/64.f>56)gemFrame=~0u;
        const Pixel* card=nullptr;
#ifdef FEZ_FULL
        if(!g.tour.visible&&g.preview.active()&&g.act==Act::Free){
            int node=g.preview.node;
            card=cards::postcard(node<0?unsigned(cards::DoorKey):cards::Preview+node);
        }
#endif
        projection::companion<true>({sceneX(center),sceneY(center)},g.dotLight,g.clock,spin,yaw,size,sceneScale/64.f,opacity,
            [&](int i,int j){return pixels[j*256+i];},
            [&](int i,int j,Pixel c){pixels[j*256+i]=c;},&dotRows,card);
    }
    void flare(int u,int v,int size,int gain){
        if(!gain||size<2)return;
        // The authored 32x32 halo uses nearest sampling. Walk each
        // constant-colour run only once, then add on the full LCD.
        int x0=u-size/2,y0=v-size/2,step=(32<<16)/size;
        int right=x0+size<256?x0+size:256,bottom=y0+size<192?y0+size:192;
        int start=x0<0?0:x0;
        if(start>=right||y0>=bottom)return;
        struct Span {uint16_t start,end,k;};
        Span runs[32];
        unsigned count=0;
        for(int x=start;x<right;){
            int k=((x-x0)*step+step/2)>>16,first=x;
            do ++x;while(x<right&&(((x-x0)*step+step/2)>>16)==k);
            runs[count++]={uint16_t(first),uint16_t(x),uint16_t(k)};
        }
        for(int j=y0<0?0:y0;j<bottom;j++){
            auto data=projection::halo+32*(((j-y0)*step+step/2)>>16);
            auto dst=pixels+j*256;
            for(unsigned n=0;n<count;n++){
                auto q=runs[n];auto ink=projection::fade(data[q.k],gain);
                if(!ink)continue;
                for(int i=q.start;i<q.end;i++)dst[i]=projection::add(dst[i],ink);
            }
        }
    }
    // One world-space centre for the outline, wire, coloured tesseract,
    // rotating solid and flash. The Game owns the waves and angular speed.
    __attribute__((noinline)) void summonHex(const Game& g){
        using projection::nearest;
        using P=projection::Point;
        Vec3 center=g.gem();
        int u=sceneX(center),v=sceneY(center);
        float pitch=sceneScale/64.f;
        float t=g.actTime, expansion=bounded((t-12)/2.75f);
        float dim=bounded(t/12);dim*=dim;
        float darkness=.375f*dim*dim*(1-expansion);
        float size=37.5f*expansion*(2-expansion),alpha=.5f+.25f*expansion;
        float fill=bounded((t-8)/4);
        float light=bounded((t-22.25f)/1.75f),power=light*light*light;
        int glow=nearest(pitch*(16*fill+20*power)),gain=nearest(t<22.25f?16*fill:24+8*power);
        bool field=size*pitch>56;
        if(field)lightField(g,size,alpha,u,v,glow,gain,nearest(32*darkness));
        else{
            wash(0x8000,darkness);
            if(expansion>0)companion(g,g.dot(),g.ritual.dotAngle,0,size,alpha);
        }
        auto edge=[&](P a,P b,float alpha){
            int strength=nearest(32*bounded(alpha));
            if(!strength)return;
            projection::line(a,b,[&](int i,int j){
                auto& p=pixels[j*256+i];p=blend(p,0xffff,strength);
            });
        };
        auto ring=[&](float scale,float alpha){
            int dx=nearest(pitch*scale*2.828427125f),dy=nearest(pitch*scale*1.154700538f);
            int h=nearest(pitch*scale*3.464101615f);
            P path[]={{u,v-h},{u+dx,v-dy},{u+dx,v+dy},{u,v+h},{u-dx,v+dy},{u-dx,v-dy}};
            for(int i=0;i<6;i++)edge(path[i],path[(i+1)%6],alpha);
        };
        float appear=bounded(t/3);appear*=1.75f-.75f*appear;
        float wire=bounded((t-3)/5);wire=wire*wire*wire;
        if(t<8)ring(4-3*appear,appear*(1-wire));
        if(t<14.75f)for(float w:g.ritual.waves)if(w>1){
            float a=(w-1)*.25f;ring(w,1-a*a);
        }
        if(wire<=0)return;
        CubePose q=CubePose::receiver(g.ritual.phi);
        P corners[8];
        for(unsigned i=0;i<8;i++){
            Vec3 p=q.rotate({i&1?2.f:-2.f,i&2?2.f:-2.f,i&4?2.f:-2.f});
            corners[i]={u+nearest(pitch*p.x),v-nearest(pitch*p.y)};
        }
        if(fill<1)for(int i=0;i<8;i++)for(int k=1;k<=4;k*=2)
            if(!(i&k))edge(corners[i],corners[i|k],wire*(1-fill));
        if(fill<=0)return;
        if(light>0)for(unsigned i=0;i<128;i+=8){
            float k=i?power*light*512/i:10;
            if(k<.015625f)break;
            float a=((randomColor(i+1101)&65535)/65535.f)*6.283185307f,cs=cosf(a),sn=sinf(a);
            float len=.75f*pitch*fminf(k*k,50),half=.00625f*pitch*fminf(k*k,100);
            int dx=nearest(len*cs),dy=nearest(len*sn),ax=nearest(half*sn),ay=nearest(half*cs);
            Pixel c=1057*nearest(8*bounded(k));
            projection::quad({u,v},{u+dx+ax,v-dy+ay},{u+dx-ax,v-dy-ay},{u,v},[&](int x,int y){
                auto& p=pixels[y*256+x];p=projection::add(p,c);
            });
        }
        Vec3 axes[]={{1,0,0},{0,1,0},{0,0,1}};
        for(unsigned axis=0;axis<3;axis++){
            auto n=q.rotate(axes[axis]);
            unsigned start=n.z>=0?1u<<axis:0,a=1u<<((axis+1)%3),b=1u<<((axis+2)%3);
            float lighting=.44f+.22f*fabsf(n.z)+(n.z<0?-1:1)*(.22f*n.y-.13f*n.x);
            Pixel ink=0x8000|1057*nearest(31*bounded(lighting+.5f*(fill+power)));
            unsigned alpha=nearest(fill*32);
            projection::quad(corners[start],corners[start|a],corners[start|a|b],corners[start|b],
                [&](int x,int y){auto& p=pixels[y*256+x];p=blend(p,ink,alpha);});
        }
        if(!field)flare(u,v,glow,gain);
    }
    RitualAtlas atlas{};
    bool ritualLoaded=false;
    void templeSky(const Game& g){
        if(!ritualLoaded){
            unsigned at=bank.catalog().levels[Elders].local+bank.catalog().hexa-bufWidth(sizeof atlas);
            if(!fetch(at,&atlas,sizeof atlas))fault(10);
            ritualLoaded=true;
        }
        float opacity=g.skyFade();
        if(opacity<=0)return;
        wash(rgb8(0x341624),opacity);
        float q=g.ritual.trailTime/6;q*=q;q*=q;
        unsigned tail=projection::nearest(q*24*256);
        int gain=projection::nearest(32*opacity);
        for(unsigned j=0;j<atlas.count;j++){
            auto& star=atlas.stars[j];
            Pixel color=projection::fade(star.color,gain);
            auto dst=pixels+star.y*256+star.x;
            *dst=projection::add(*dst,color);
            if(tail){
                unsigned k=randomColor(j+117649)&65535;
                k=k*k>>16;k=k*k>>16;
                unsigned length=(tail*k+0x800000u)>>24;
                // Keep the rise and fall of the trail, at most
                // one eighth of the LCD width at the peak.
                if(length>32)length=32;
                if(length>star.x)length=star.x;
                if(length<2)continue;
                int step=(32<<12)/length;
                for(unsigned i=1;i<length;i++)
                    dst[-int(i)]=projection::add(dst[-int(i)],projection::fade(color,32-((i*step)>>12)));
            }
        }
    }
    void ritualDust(const Game& g){
        const auto& h=g.ritual;
        float fade=g.act==Act::Burst?bounded(1-10*g.actTime):1;
        float limit=6144.f/sceneScale+.125f;
        int radius=sceneScale>=3072?2:sceneScale>=1536?1:0;
        float low=g.camera.y-limit,high=g.camera.y+limit;
        auto key=[](float f){int x;__builtin_memcpy(&x,&f,4);return x<0?-int(unsigned(x)&0x7fffffffu):x;};
        int l=key(low),r=key(high);
        for(unsigned j=0;j<h.sparkCount;j++){
            auto& p=h.sparks[j];
            if(key(p.pos.y)<l||key(p.pos.y)>r)continue;
            int u=sceneX(p.pos),v=sceneY(p.pos),d=z(p.pos);
            if(unsigned(u+radius)>=unsigned(256+2*radius)||unsigned(v+radius)>=unsigned(192+2*radius))continue;
            float k=31*fade*p.brightness();
            Pixel lamp=projection::nearest(k*p.color.x)|(projection::nearest(k*p.color.y)<<5)|
                       (projection::nearest(k*p.color.z)<<10);
            for(int y=-radius;y<=radius;y++)for(int x=-radius;x<=radius;x++){
                if(unsigned(u+x)>=256||unsigned(v+y)>=192)continue;
                int i=(v+y)*256+u+x;
                if(d>=depth[i]){
                    int level=32-4*(x*x+y*y);
                    pixels[i]=projection::add(pixels[i],projection::fade(lamp,level));
                }
            }
        }
    }
    void beam(const Game& g){
        const auto& h=g.ritual;
        bool masked=g.act<Act::BeamGrow;
        float t=g.actTime,width=Ceremony::beamWidth,height=h.beamHeight,alpha=h.beamOpacity,mid=h.beamOrigin;
        if(g.act==Act::Disappear)alpha*=g.hexOpacity();
        if(!masked){
            mid=g.gem().y;height=Ceremony::wideRadius;width=2;alpha=.5f;
            if(g.act==Act::BeamGrow&&t<3.5f){
                float tiny=powf(bounded(t),5),expand=powf(bounded(2*(t-3)),5);
                width=.0625f*tiny+height*expand;
                if(t<=3)height*=1.5f;
                alpha=.6f*tiny+.4f*expand;
            }
        }
        if(width<=0||alpha<=0)return;
        float pitch=sceneScale/64.f,feet=g.hero().y+Player::Height*.5f+.1875f;
        int u=sceneX(g.story.origin);
        auto row=[&](float y){return 96+projection::nearest((g.camera.y-y)*pitch);};
        int start=row(mid+height*.5f),end=row(mid-height*.5f),notch=row(feet);
        int half=projection::nearest((Player::Radius+.109375f)*pitch);
        constexpr Pixel beamInk=rgb8(0xffb2dd),space=rgb8(0x341624);
        unsigned size=projection::nearest(width*pitch);
        if(!size)size=1;
        unsigned outer=projection::nearest(2*width*pitch);
        if(!outer)outer=1;
        int left=u-int(size)/2,rim=u-int(outer)/2;
        int x0=masked?left:rim,x1=x0+int(masked?size:outer);
        if(x0<0)x0=0;
        if(x1>256)x1=256;
        if(x0<x1){
            // Combine the two vertical passes on unoccluded sky. Keep
            // both integer blend steps on stars, scenery and text.
            struct Ray {uint8_t a,b;Pixel background;};
            Ray table[256];
            for(int i=x0;i<x1;i++){
                unsigned k=unsigned(i-left),m=unsigned(i-rim);
                int a=k<size?projection::nearest(alpha*atlas.beam[0][k*128/size]/8):0;
                int b=!masked&&m<outer?projection::nearest(.4f*atlas.beam[1][m*128/outer]/8):0;
                table[i]={uint8_t(a),uint8_t(b),blend(blend(space,beamInk,a),beamInk,b)};
            }
            int bottom=masked&&notch>end?notch:end;
            if(bottom>192)bottom=192;
            alignas(4) Pixel band[256];
            bool full=!masked&&x1-x0>128;
            if(full){
                for(int x=0;x<x0;x++)table[x]={0,0,space};
                for(int x=x1;x<256;x++)table[x]={0,0,space};
            }
            if(full)for(int x=0;x<256;x++)band[x]=table[x].background;
            for(int y=start<0?0:start;y<bottom;y++){
                auto dst=pixels+256*y;
                if(full){
                    constexpr unsigned pair=unsigned(space)|(unsigned(space)<<16);
                    auto in=reinterpret_cast<unsigned*>(dst);
                    auto light=reinterpret_cast<const unsigned*>(band);
                    for(unsigned j=0;j<128;j+=4){
                        if(in[j]==pair&&in[j+1]==pair&&in[j+2]==pair&&in[j+3]==pair){
                            in[j]=light[j];in[j+1]=light[j+1];in[j+2]=light[j+2];in[j+3]=light[j+3];
                        }else for(unsigned x=2*j;x<2*j+8;x++){
                            auto q=table[x];
                            dst[x]=dst[x]==space?q.background:blend(blend(dst[x],beamInk,q.a),beamInk,q.b);
                        }
                    }
                    continue;
                }
                for(int x=x0;x<x1;x++){
                    if(masked&&y>=(x>=u-half&&x<u+half?notch:end))continue;
                    auto q=table[x];
                    if(dst[x]==space)dst[x]=q.background;
                    else dst[x]=blend(blend(dst[x],beamInk,q.a),beamInk,q.b);
                }
            }
        }
        if(g.act!=Act::Matrix||t>=13||!h.wordCount)return;
        const auto& r=g.room();
        float center=(feet+Ceremony::beamFloor)*.5f;
        float fade=1-bounded((t-10)/3);
        int gain=projection::nearest(32*bounded(.5f+.75f*fade*fade));
        int ceiling=row(center+height*.5f),floor=row(Ceremony::beamFloor);
        // Group the scrolling words by glyph to read each texture once.
        for(unsigned glyph=2;glyph<10;glyph++){
            unsigned id=r.clips[r.sprites[glyph].idle].begin;
            Graphic f{};
            if(!bank.asset(bank.entry().assets+id*sizeof f,&f,sizeof f)||!f.w||!f.h||
               f.w*f.h>16384||!bank.asset(f.offset,sprite,f.w*f.h*2))fault(10);
            gemFrame=~0u;
            for(unsigned k=0;k<h.wordCount;k++){
                auto& word=h.words[k];if(word.glyph!=glyph)continue;
                int left=u+projection::nearest((1.f/32-word.x-f.w/32.f)*pitch);
                int top=row(center+word.y+f.h/32.f);
                for(int j=0;j<f.h;j++){
                    int y=top+scaleEdge(j,sceneScale);
                    if(y<ceiling||y>=floor||unsigned(y)>=192)continue;
                    for(int i=0;i<f.w;i++){
                        Pixel ink=sprite[j*f.w+i];if(!ink)continue;
                        int x=left+scaleEdge(i,sceneScale);
                        if(unsigned(x)>=256||(y>=notch&&x>=u-half&&x<u+half))continue;
                        auto& bg=pixels[y*256+x];
                        auto channel=[&](int bit){
                            unsigned c=(((ink>>bit)&31)*((bg>>bit)&31)*gain+248)/496;
                            return (c>31?31:c)<<bit;
                        };
                        bg=0x8000|channel(0)|channel(5)|channel(10);
                    }
                }
            }
        }
    }
