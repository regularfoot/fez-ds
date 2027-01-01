    // The movie shares the gameplay buffers. Keep the vertex math out of
    // the pixel loop and clip each face before touching the framebuffer.
    struct Vertex2 {int x,y;};
    static Pixel addLight(Pixel bg,Pixel ink){
        unsigned r=(bg&31)+(ink&31),g=(bg&992)+(ink&992),b=(bg&31744)+(ink&31744);
        return 0x8000|(r>31?31:r)|(g>992?992:g)|(b>31744?31744:b);
    }
    void face(Vertex2 a,Vertex2 b,Vertex2 c,Vertex2 d,Pixel color,bool light=false){
        Vertex2 p[]={a,b,c,d,a};
        int lo=192,hi=0;
        int16_t l[192],r[192];
        for(int i=0;i<4;i++){if(p[i].y<lo)lo=p[i].y;if(p[i].y>hi)hi=p[i].y;}
        if(lo<0)lo=0;
        if(hi>192)hi=192;
        if(lo>=hi)return;
        for(int j=lo;j<hi;j++){l[j]=256;r[j]=0;}
        for(int i=0;i<4;i++){
            Vertex2 u=p[i],v=p[i+1];
            if(u.y==v.y)continue;
            if(u.y>v.y){auto t=u;u=v;v=t;}
            int y0=u.y<lo?lo:u.y,y1=v.y>hi?hi:v.y;
            int dx=(v.x-u.x)*1024/(v.y-u.y);
            int t=u.x*1024+dx*(y0-u.y)+dx/2+512;
            for(int j=y0;j<y1;j++,t+=dx){
                int k=t>>10;
                if(l[j]>k)l[j]=k;
                if(r[j]<k)r[j]=k;
            }
        }
        for(int j=lo;j<hi;j++){
            int last=r[j]>256?256:r[j];
            Pixel* row=pixels+j*256;
            for(int i=l[j]<0?0:l[j];i<last;i++)row[i]=light?addLight(row[i],color):color;
        }
    }
    void wash(Pixel color,float opacity){
        int n=int(32*bounded(opacity)+.5f);
        if(!n)return;
        if(n==32){
            scanline::fill(pixels,color|(unsigned(color)<<16),192);
            return;
        }
        // Pack three independent fixed-point channels. During the
        // ceremony the gradient often covers a whole line in one colour.
        constexpr unsigned mask=0x03e07c1fu;
        unsigned fg=((color|(unsigned(color)<<16))&mask)*n;
        auto mix=[&](unsigned p){
            unsigned b=(p|(p<<16))&mask;
            unsigned value=((b*(32-n)+fg)>>5)&mask;
            return 0x8000|(value&0x7c1f)|(value>>16);
        };
        auto dst=reinterpret_cast<unsigned*>(pixels);
        unsigned previous=~dst[0],pair=0;
        for(int j=0;j<256*96;j+=4){
            if(dst[j]==previous&&dst[j+1]==previous&&dst[j+2]==previous&&dst[j+3]==previous){
                dst[j]=dst[j+1]=dst[j+2]=dst[j+3]=pair;
                continue;
            }
            for(int k=j;k<j+4;k++){
                unsigned raw=dst[k];
                if(raw!=previous){
                    previous=raw;
                    unsigned lo=mix(raw&65535);
                    pair=lo|(((raw&65535)==(raw>>16)?lo:mix(raw>>16))<<16);
                }
                dst[k]=pair;
            }
        }
    }
    void burst(const Finale& e,int u,int v){
        float white=e.white;
        if(e.glow>.8f)white=fmaxf(white,(e.glow-.8f)*5);
        if(white>=1){wash(0xffff,1);return;}
        if(e.wash>0)wash(0xffff,e.wash*.7f);
        if(e.glow>0){
            for(unsigned k=0;k<e.rays;k+=1+e.rays/28){
                auto& b=e.beam[k];
                float cs=cosf(b.angle),sn=sinf(b.angle);
                float len=fminf(325,b.length*e.scale*16);
                int h=1+int(b.width*e.scale*9);
                int x0=u+int(cs*len),y0=v+int(sn*len),dx=int(sn*h),dy=int(cs*h);
                unsigned light=unsigned(25*b.light);
                face({u,v},{x0+dx,y0-dy},{x0-dx,y0+dy},{u,v},Pixel(light*1057),true);
            }
            int radius=int(fminf(240,10+19*e.glare));
            // One reciprocal for all pixels. A correction at exact
            // boundaries keeps the original floor(32*q/radius^2).
            unsigned square=radius*radius,inv=(1u<<30)/square;
            for(int j=-radius;j<=radius;j++)if(unsigned(j+v)<192){
                int extent=radius-(j<0?-j:j)/2;
                int first=-extent < -u ? -u : -extent;
                int last=extent>255-u?255-u:extent;
                int row=int(square)-j*j;
                Pixel* dst=pixels+(j+v)*256;
                for(int i=first;i<=last;i++){
                    int q=row-i*i;
                    if(q<=0)continue;
                    unsigned n=(unsigned(q)*inv)>>25;
                    if((n+1)*square<=unsigned(q)*32)++n;
                    dst[i+u]=blend(dst[i+u],0xffff,n);
                }
            }
        }
        if(white>0)wash(0xffff,white);
    }
    // Project the same three visible faces for fragments and the film's
    // distant isometric cubes. The horizon passes through the side corners.
    void iso(int u,int v,int half,Pixel ink){
        if(half<1)return;
        int h=(half*3+2)/5;
        Pixel left=blend(0x8000,ink,18),right=blend(0x8000,ink,25);
        if(half<=1){
            if(unsigned(u)<256&&unsigned(v)<192)pixels[v*256+u]=ink;
            return;
        }
        for(int j=-h*2;j<h*2;j++)if(unsigned(v+j)<192){
            int d=j<0?-j-1:j,w=d<h?half:(h*2-d)*half/h;
            for(int i=-w;i<w;i++)if(unsigned(i+u)<256){
                int x=i<0?-i-1:i;
                pixels[(j+v)*256+u+i]=j<0&&x*h<half*(j+h*2)&&x*h>=half*(j+h)?ink:i<0?left:right;
            }
        }
    }
    // OpenTreasure releases the item halfway through the eased orbit.
    // The existing adventure step alone commits it when the pose ends.
#if defined(__arm__) && !defined(__clang__)
    __attribute__((target("thumb"),optimize("Os")))
#endif
    void chestPrize(const Game& g){
        float s=g.lidStep();
        if(s<=.5f)return;
        auto p=g.effectPos;
        p.y+=4*(s-.5f)-.125f;
        const auto& item=g.room().items[g.acquired];
        unsigned kind=item.actor();
        float yaw=-2*(g.effectTime-1)-g.drawAngle()*1.570796327f;
        float face=cosf(yaw);
        if(item.artifact()||kind==TreasureMap){
            // Same 64x64 atlas pages and yaw steps as the inventory.
            unsigned id=item.artifact()?34+144*(kind-NumberCube)+(reward::rounded(yaw*1.9098593f)%12+12)%12
                                      :2*item.variant+(face<0);
            unsigned offset=bank.catalog().treasures+8192*id;
            if(offset!=gemFrame){
                if(id>=610||!fetch(offset,sprite,8192))fault(12);
                gemFrame=offset;
            }
            stampScene(p,64,64,512,32,item.artifact()?32:2+int(30*fabsf(face)));
            return;
        }
        int u=x(p),v=y(p);
        if(kind==SmallKey){
            int w=2+int(4*fabsf(face));
            for(int j=-10;j<10;j++)for(int i=-w;i<w;i++){
                if(unsigned(u+i)>=256||unsigned(v+j)>=192)continue;
                int a=face<0?-1-i:i;
                bool gold=j<1?(j< -7||j>=-2||a<2-w||a>=w-2):
                    (a>=-2&&a<1)||(a>0&&((j>=4&&j<6)||j>=8));
                if(gold)pixels[(v+j)*256+u+i]=a==-w||j==-10?0xffff:rgb8(0xffcb16);
            }
        }else{
            int w=8+int(3*fabsf(sinf(2*yaw)));
            iso(u,v,w,kind==AntiCube?rgb8(0xe374ff):rgb8(0xffdc24));
        }
    }
#if defined(__arm__) && !defined(__clang__)
    __attribute__((target("thumb"),optimize("Os")))
#endif
    void prize(const Game& g){
        using reward::Prize;
        auto p=g.floatingItem(g.acquired);
        reward::View camera{p,reward::rounded(4096*co),reward::rounded(4096*si),{x(p)*16,y(p)*16}};
        auto paint=[&](int u,int v)->Pixel&{return pixels[256*v+u];};
        reward::Canvas<decltype(paint)>{paint,camera}.assembly(g.effectTime,256,
            g.effect==Reward::Cube?Prize::Gold:g.effect==Reward::Anti?Prize::Anti:Prize::Heart,g.collector.time);
    }
    // Same three moving gradients as lesser.inc. Scale to 16 px per tile,
    // accumulating each channel independently where the columns converge.
#if defined(__arm__) && !defined(__clang__)
    __attribute__((target("thumb"),optimize("Os")))
#endif
    void gateBeams(const Game& g){
        auto& w=g.warp;
        if(!w.intensity||w.hidden()||!g.room().hasGate())return;
        auto p=g.room().gatePanel();
        float t=w.travelling?w.time:0;
        float power=powf(bounded((t-1)*.5f),3);
        float length=8*(.9f*powf(bounded((t-3)/1.25f),10)+.1f*power);
        float collapse=.6f*powf(bounded((t-3)/1.375f),10)+.4f*power;
        int radius=reward::rounded(8-7*collapse);
        float height=length+((w.phase==LesserWarp::Rising||w.phase==LesserWarp::Lowering)?.25f+.75f*w.rise():1);
        float spread=(.75f+.1f*length)*(1-powf(bounded((t-2)*.5f),7));
        int h=px(4.5f*height);
        int slope=int(31*65536*w.intensity*w.intensity)/(h*radius);
        for(int i=0;i<3;i++){
            float phase=i*1.570796327f;
            int u=x(p)+px(cosf(.5f*w.clock+phase+t*t)*spread);
            int bottom=y(p)+px(2-.375f*sinf(w.clock*1.5f+phase)+1.125f*length-(i-1)*.3f-.75f*height);
            int shift=i*5;
            for(int j=0;j<h&&j<=bottom;j++){
                if(bottom-j>=192)continue;
                int gain=slope*(h-j);
                for(int k=1-radius;k<radius;k++)if(unsigned(u+k)<256){
                    auto& dst=pixels[(bottom-j)*256+u+k];
                    int light=(gain*(radius-(k<0?-k:k))+32768)>>16;
                    if(!light)continue;
                    int c=((dst>>shift)&31)+light;
                    dst=(dst&~(31<<shift))|0x8000|((c>31?31:c)<<shift);
                }
            }
        }
    }
    void shards(const Game& g){
        if(!g.assembling&&!g.collector.flying&&!(g.receivedBits()&7))return;
        auto center=g.assembling?g.effectPos:g.collectorPos();
        if(g.assembling)center.y+=.1f*sinf(g.collector.time*float(M_PI));
        reward::View camera{center,reward::rounded(4096*co),reward::rounded(4096*si),
            {x(center)*16,y(center)*16}};
        reward::draw(g,camera,g.zoom(),256,
            [&](int u,int v)->Pixel&{return pixels[256*v+u];});
    }
    void heart(const Game& g){
        const auto& h=g.heart;
        if(h.phase==Game::Heart::Absent)return;
        auto at=h.center();
        // Three diamonds from the inventory. Scatter individual triles
        // using the temple's original delay for each fragment.
        for(unsigned k=0;k<g.inventory.hearts&&k<3;k++){
            for(int z=-1;z<=1;z+=2)for(int j=-1;j<=1;j+=2)for(int i=-1;i<=1;i+=2){
                Vec3 p{(k==0?-.5f:.5f)+i*.25f,(k==2?.5f:-.5f)+j*.25f,z*.25f};
                float f=1+h.scatter(p);
                float dx=(p.x+p.y)*.707107f,dy=(p.y-p.x)*.707107f;
                Vec3 w{at.x+dx*f,at.y+dy*f,at.z+p.z*f};
                iso(x(w),y(w),5,z<0?rgb8(0xa01357):j>0?rgb8(0xff88a2):rgb8(0xff285b));
            }
        }
        if(h.phase==Game::Heart::Shine)burst(g.ending,x(g.ending.origin),y(g.ending.origin));
    }
    void reconstructionCube(const Game& g){
        const auto& e=g.ending;
        if(e.hex){
            int k=int(roundf(e.angle*HexSteps/float(2*M_PI)))%int(HexSteps);
            unsigned offset=bank.catalog().hexa+unsigned(k)*HexSize*HexSize*sizeof(Pixel);
            if(offset!=gemFrame){
                unsigned base=bank.catalog().levels[Elders].local;
                if(!fetch(base+offset,sprite,HexSize*HexSize*sizeof(Pixel)))fault(10);
                gemFrame=offset;
            }
            for(unsigned j=0;j<HexSize;j++)for(unsigned i=0;i<HexSize;i++){
                Pixel c=sprite[j*HexSize+i];
                if(c)pixels[(j+16)*256+72+i]=c;
            }
            return;
        }
        // A single inverted backdrop under the visible cells, instead of
        // substituting 64 coloured blocks for the empty half of the box.
        unsigned frame=unsigned(roundf(e.angle*CellSteps/float(2*M_PI)))%CellSteps;
        float angle=frame*(float(2*M_PI)/CellSteps);
        Basis b;b.identity();b.rotate(1,-.78539816f);b.rotate(0,.61547971f);
        b.rotate(1,angle+1.57079633f);
        auto project=[&](int i,int j,int k){
            int16_t local[]={int16_t(i),int16_t(j),int16_t(k)};
            return Vertex2{128+((b.apply(0,local)+2048)>>12),72-((b.apply(1,local)+2048)>>12)};
        };
        auto abgr=[](unsigned c){return Pixel(0x8000|((c>>3)&31)|((c>>6)&992)|((c>>9)&31744));};
        unsigned front=(b.row[2][0]>0?1:0)|(b.row[2][1]>0?2:0)|(b.row[2][2]>0?4:0);
        Vertex2 corners[8];
        for(unsigned j=0;j<8;j++)corners[j]=project(j&1?32:-32,j&2?32:-32,j&4?32:-32);
        for(int j=0;j<3;j++){
            unsigned h=front&(1<<j),ax=1<<((j+1)%3),ay=1<<((j+2)%3);
            face(corners[h],corners[h^ax],corners[h^ax^ay],corners[h^ay],abgr(e.light)^0x7fff);
        }
        if(e.stage==Finale::Flicker)return;
        unsigned offset=bank.catalog().treasures+EndCells+frame*CellBytes;
        if(gemFrame!=offset){
            if(!fetch(offset,sprite,CellBytes))fault(10);
            gemFrame=offset;
        }
        unsigned reverse=(front&1?0:12)|(front&2?0:48)|(front&4?0:3);
        unsigned gold=g.awardedGold();
        for(unsigned n=0;n<64;n++){
            unsigned i=n^reverse;
            if(i>=e.count||!e.colors[i])continue;
            Vertex2 at=project(int((i>>2)&3)*16-24,int(i>>4)*16-24,int(i&3)*16-24);
            auto model=sprite+(i<gold?0:CellWidth*CellWidth);
            Pixel tint=abgr(e.colors[i]);
            for(int y=0;y<int(CellWidth);y++)for(int x=0;x<int(CellWidth);x++){
                int u=at.x+x-int(CellWidth)/2,v=at.y+y-int(CellWidth)/2;
                Pixel c=model[y*CellWidth+x];
                if(c&&unsigned(u)<256&&unsigned(v)<192)pixels[v*256+u]=(c&tint)^0x7fff;
            }
        }
    }
    void faults(const Game& g){
        bool end=g.ending.rebuild();
        auto& fx=g.ritual.faults;
        unsigned count=end?unsigned(g.glitch()*75):fx.active;
        if(!count)return;
        if(gemFrame!=~1u){
            if(!fetch(bank.catalog().treasures+EndNoise,sprite,32768))fault(10);
            gemFrame=~1u;
        }
        unsigned seed=unsigned(g.clock*24)*1901;
        auto sample=[&](unsigned i){return (randomColor(i+seed)&65535)/65535.f;};
        for(unsigned i=0;i<count;i++){
            int x,y,w,h,u,v;
            if(end){
                x=int(sample(i)*416)-216;y=int(sample(i+991)*256)-136;
                w=8+int(sample(i+449)*7)*8;h=8+int(sample(i+781)*3)*8;
                u=int(sample(i+1099)*32)*16;v=int(sample(i+2081)*32)*16;
            }else{
                auto& b=fx.blocks[i];if(b.hidden)continue;
                x=(int(b.x)-27)*8;y=(15-int(b.y)-b.height)*8;
                w=b.width*8;h=b.height*8;u=b.u*16;v=b.v*16;
            }
            int rate=end?1:2;
            for(int j=0;j<h;j++)for(int k=0;k<w;k++){
                int a=128+(x+k)*4/5,b=96-(y+j)*4/5;
                Pixel c=sprite[(((v+(h-j)*rate)&511)>>2)*128+(((u+k*rate)&511)>>2)];
                if(c&&unsigned(a)<256&&unsigned(b)<192)pixels[b*256+a]=c;
            }
        }
    }
    void reconstruct(const Game& g){
        auto& e=g.ending;
        if(!e.frozen){
            wash(e.hex?0x8000:0xffff,1);
            scanline::fill(depth,0x80808080u,192);
            if(e.stage!=Finale::Zoom)reconstructionCube(g);
            hero(g,e.stage==Finale::Zoom?int(1024*fminf(1,e.zoom/3)):1024,!e.hex);
            if(e.stage==Finale::Zoom){
                float k=1-bounded(e.time/10);wash(0xffff,k*k);
            }
            if(e.stage==Finale::Shine)burst(e,128,72);
        }
        if(e.noise)faults(g);
    }
    static unsigned randomColor(unsigned x){
        x=(x^(x>>16))*0x7feb352du;
        x=(x^(x>>15))*0x846ca68bu;
        return x^(x>>16);
    }
    static constexpr Pixel violet=rgb8(0x0f011b),cyan=rgb8(0x45f9ff);
    // FilmMesh::drum emits eight wedges with alpha falling from the centre
    // to zero at the two moving vertices. Add the common stage flare.
    void drum(const Game& g){
        const auto& e=g.ending;
        bool solo=e.film==Finale::Solo;
        float u=bounded(e.time/(solo?15:4.5f)),t=bounded(25*u);
        float a=solo?1-(1-t)*(1-t)*(1-t):1-t*t*t;
        if(a<=0)return;
        // The beam mask is sampled on a 4-pixel grid. Its centre,
        // angle, changing radius and the eight wedges follow the script.
        // Leave the actual sky, village and character at LCD resolution.
        constexpr int S=4,W=256/S,H=192/S;
        uint8_t amount[H*W]{};
        float radius=((solo?280:200)-40*sinf(e.time*5))*a*(.64f/S);
        for(int i=0;i<8;i++){
            float angle=e.angle*(solo?.025f*(1+u):.05f)+i*.7853981634f;
            float ax=-sinf(angle)*radius,ay=-cosf(angle)*radius;
            float bx=-sinf(angle+.3926990817f)*radius,by=-cosf(angle+.3926990817f)*radius;
            float norm=1/(ax*by-ay*bx);
            int kx=int((by-ay)*norm*16384),ky=int((ax-bx)*norm*16384);
            int alpha=int(a*22);
            projection::spans({32,25},{32+int(ax),25+int(ay)},{32+int(bx),25+int(by)},{32,25},
                [&](int y,int first,int last){
                    if(y>=H)return;
                    if(last>W)last=W;
                    for(int x=first;x<last;x++){
                        int f=16384-(x-32)*kx-(y-25)*ky;
                        if(f>0)amount[W*y+x]=(alpha*f)>>14;
                    }
                });
        }
        auto pos=g.player.pos;pos.y+=Player::Height*.5f;
        Radiance glow(x(pos),y(pos),px(((solo?14:10)-2*sinf(e.time*5))*a),int(11*a),projection::halo);
        for(int y=0;y<192;y+=S)for(int x=0;x<256;x+=S){
            unsigned force=amount[y/S*W+x/S];
            Pixel lamp=glow.sample(x+S/2,y+S/2);
            if(!(force|lamp))continue;
            auto ptr=pixels+y*256+x;
            auto illuminate=[&](Pixel p){
                return projection::add(blend(p,rgb8(0xffff73),force),lamp);
            };
            unsigned base=*ptr,val=illuminate(base);
            base|=base<<16;val|=val<<16;
            for(int i=0;i<S;i++,ptr+=256){
                auto dst=reinterpret_cast<unsigned*>(ptr);
                if(y<80||(dst[0]==base&&dst[1]==base))dst[0]=dst[1]=val;
                else for(int j=0;j<S;j++)ptr[j]=illuminate(ptr[j]);
            }
        }
    }
    struct FilmPlate {
        unsigned room=~0u,side=~0u;
        int x,y,shade;
        float age;
    } plate;
    void filmBackdrop(const Game& g,unsigned angle,bool village){
        auto& m=plate;
        auto& e=g.ending;
        prepareTerrain(angle);
        int shade=0;
        if(village){
            float s=sinf(bounded(e.time/57)*1.570796327f);
            shade=projection::nearest(32*s*s*s*s);
        }
        // Only these locked film cameras draw straight from terrain
        // to the actor. Preserve all depth values, the moving lens and
        // the foreground animation. Refresh the distant clouds at 6 Hz.
        unsigned base=bank.landscape+bank.cached+bank.slots*sizeof(Tile);
        bool reuse=base+sizeof(Layer)<=bank.limit&&(village||e.film==Finale::Solo||e.film==Finale::DrumZoom);
        if(reuse&&m.room==g.location&&m.side==angle&&m.x==left&&m.y==top&&m.shade==shade&&
           e.time>=m.age&&e.time-m.age<1.f/6){
            auto& data=*reinterpret_cast<const Layer*>(bank.area+base);
            memcpy(pixels,data.color,sizeof pixels);memcpy(depth,data.depth,sizeof depth);
            return;
        }
        background(g);terrain(g,angle);
        if(shade)wash(violet,shade/32.f);
        if(reuse){
            m={g.location,angle,left,top,shade,e.time};
            auto& data=*reinterpret_cast<Layer*>(bank.area+base);
            memcpy(data.color,pixels,sizeof pixels);memcpy(data.depth,depth,sizeof depth);
        }else m.room=~0u;
    }
    __attribute__((noinline)) void closeUp(const Game& g,unsigned angle){
        const auto& e=g.ending;
        bool village=e.film==Finale::Pixelizer;
        filmBackdrop(g,angle,village);
        if(e.film==Finale::Solo||e.film==Finale::JumpUp)drum(g);
        bool grid=village&&e.time>=54;
        if(!grid)hero(g);
        // Match the resolution steps of the low-resolution target. Pixel
        // centres, including the last fractional cell, stay camera centred.
        int cols=village?int(e.pixelWidth()):256,rows=village?int(e.pixelHeight()):192;
        if(cols>256)cols=256;
        if(rows>192)rows=192;
        if(cols<1)cols=1;
        if(rows<1)rows=1;
        int pitch=int(65536*bounded((village?2.f:4.f)/e.zoom));
        if(pitch>=65535&&cols==256&&rows==192&&!grid)return;
        // Find source coordinates once per axis. The lens repeats
        // many rows verbatim, especially in the final six-block grid.
        memcpy(depth,pixels,sizeof pixels);
        uint8_t sx[256];
        // Exact cell centres without integer division per row or column.
        struct Grid {
            int n,w,edge=0,pos=0,step,extra,phase;
            Grid(int count,int width):n(count),w(width),edge(count),step(width/count),
                extra(2*(width%count)),phase(width%(2*count)){pos=width/(2*count);}
            int next(){
                int value=pos;
                edge+=2*n;
                if(edge>=2*w){
                    edge-=2*w;pos+=step;phase+=extra;
                    if(phase>=2*n){phase-=2*n;++pos;}
                }
                return value;
            }
        } column(cols,256),row(rows,192);
        int left=256,right=256,mid=256;
        for(int i=0;i<256;i++){
            int u=column.next()-128;
            sx[i]=128+((u*pitch)>>16);
            if(grid){
                if(u>=-13&&left==256)left=i;
                if(u>=0&&mid==256)mid=i;
                if(u>=13&&right==256)right=i;
            }
        }
        int prev=-1,mask=-1;
        for(int j=0;j<192;j++){
            int v=row.next()-96;
            int y=96+((v*pitch)>>16),band=grid&&v>=-26&&v<13?(v< -13?1:2):0;
            auto out=pixels+256*j;
            if(prev==y&&band==mask){memcpy(out,out-256,512);continue;}
            auto in=depth+256*y;
            for(int i=0;i<256;i+=4){
                out[i]=Pixel(in[sx[i]]);out[i+1]=Pixel(in[sx[i+1]]);
                out[i+2]=Pixel(in[sx[i+2]]);out[i+3]=Pixel(in[sx[i+3]]);
            }
            if(band)for(int i=left;i<(band==1?mid:right);i++)
                out[i]=band==1?rgb8(0xff0000):0xffff;
            mask=band;prev=y;
        }
    }
    void finalFilm(const Game& g,unsigned angle){
        const auto& e=g.ending;
        if(e.film==Finale::Wait||e.film==Finale::ZoomOut){
            int scale=e.film==Finale::Wait?1024:int(1024*bounded(e.zoom/g.room().zoom())+.5f);
            background(g);
            if(scale>0)terrain(g,angle,scale);
            if(scale==1024){actors(g);hero(g);}
            else if(scale>28)hero(g,scale);
            if(e.film==Finale::ZoomOut&&e.time>25)wash(cyan,sineEase((e.time-25)/7));
            if(e.film==Finale::Wait)wash(0x8000,e.villageFade());
            return;
        }
        // The cartridge player owns the pre-rendered shots of both endings.
        // Control-only host replays do not read the graphics archive.
        wash(e.film==Finale::Space?cyan:violet,1);
    }
