#pragma once
#include "partial_atlas.hpp"
#ifdef FEZ_FULL
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
namespace campaign {
// Sample the six directions from the stationary eye. Only used for
// ordering: a sample between rays must never remove a surface from a
// view that would have fitted in polygon memory in the first place.
struct ScopeOrder {
    // On dense maps submit the primary shell, exposed edges and
    // overlapping surfaces before the three ordinary detail passes.
    // Loaded faces need 4 bits per repeat dimension and 2 for winding.
    // During ordering bit 12 protects a stored grade. Bits 13..15 are
    // the sort key and are cleared again before drawing.
    static constexpr int Groups=6,Fixed=4096,ShiftGrade=13;
    static constexpr unsigned Mobile=Groups;
    static constexpr unsigned tier(unsigned grade){
        if(grade&SightDirectory::Overlap)return grade==SightDirectory::Nested?2:1;
        grade&=3;
        return grade?grade+2:0;
    }
    // Only the first three levels of the outline can steer a live
    // projection. A hidden tile in either neighbour stays eligible.
    static unsigned advice(unsigned a,unsigned b){
        if(!a||!b)return 0;
        if(a==SightDirectory::Overlap||b==SightDirectory::Overlap)return 1;
        if(a==SightDirectory::Nested||b==SightDirectory::Nested)return 2;
        return 3;
    }
    static constexpr unsigned Primary=256,Rim=512,Inset=1024,Other=2048;
    static_assert(Other*2==Fixed);
    static unsigned guided(unsigned rank,unsigned flags){
        if(flags&Primary)return 0;
        if(flags&(Rim|Inset|Other)){
            if(!rank||(flags&Inset))return 2;
            if(flags&Rim)return 1;
        }
        return rank;
    }
    static constexpr int Half=96,N=2*Half,Area=N*N;
    // Process a pair of opposite directions at a time. Their owners
    // use one LCD buffer each. The two depth maps share the sky buffer.
    static_assert(Area<=DepthWords && (Area*2)%512==0);
    uint16_t *depth,*owner;
    Face* list;
    const Pattern* atlas;
    unsigned count;
    // The ARM7 keeps playing during inspection. Large scenes can take
    // longer to build than the FIFO and PCM ring last together.
    static void service(){
#ifdef FEZ_FULL
        village::card::feedMusic();
#endif
    }
    static int abs(int x){return x<0?-x:x;}
    // Coordinates of fixed faces are multiples of 16. Use a single
    // reciprocal table for the screen interval and transposed depth.
    // The reciprocal table borrows the idle sprite decoder.
    int* inv;
    uint8_t* distance;
    const PartialAtlas& partial;
    const int16_t (*rotation)[3][3]=nullptr;
    // The cube map lives in world coordinates. A rotated wall still
    // uses its original, local texture. Recover the axis, exchange of
    // U and V, and reflections for an exact signed permutation.
    int orientation(const Face& f)const{
        int n=f.plane();
        if(!f.object)return n;
        if(!rotation)return -1;
        auto& m=rotation[f.model()];
        int u=(n+1)%3,v=(n+2)%3;
        for(int d=0;d<3;d++)if(abs(m[d][n])==128){
            int a=(d+1)%3,b=(d+2)%3;
            bool swapped=!m[a][u];
            int x=swapped?m[b][u]:m[a][u],y=swapped?m[a][v]:m[b][v];
            if(abs(x)!=128||abs(y)!=128||m[d][u]||m[d][v]||m[a][n]||m[b][n]||
               (swapped?m[a][u]|m[b][v]:m[b][u]|m[a][v]))return -1;
            return d|(swapped?4:0)|(x<0?8:0)|(y<0?16:0);
        }
        return -1;
    }
    // A pendulum or a drum can be between two quarter turns. At
    // arm's length keep every one of its visible facets. Farther away
    // use its dominant axis to rank it against the rest of the model.
    // The vertices and the final UVs still use the full rotation.
    int sampleAxis(const Face& f)const{
        int code=orientation(f);
        if(code>=0||!rotation||
           (abs(f.center[0])<=1024&&abs(f.height())<=1024&&abs(f.center[2])<=1024))return code;
        auto& m=rotation[f.model()];
        int n=f.plane(),u=(n+1)%3,v=(n+2)%3;
        int d=abs(m[1][n])>abs(m[0][n]);
        if(abs(m[2][n])>abs(m[d][n]))d=2;
        int a=(d+1)%3,b=(d+2)%3;
        bool swapped=abs(m[b][u])>abs(m[a][u]);
        return d|(swapped?4:0)|(m[swapped?b:a][u]<0?8:0)|(m[swapped?a:b][v]<0?16:0);
    }
    __attribute__((always_inline)) static inline bool ink(const uint8_t* bits,int code,int x,int y){
        int u=code&4?y:x,v=code&4?x:y;
        if(code&8)u=15-u;
        if(code&16)v=15-v;
        return (bits[8*v+(u>>1)]>>((u&1)*4))&15;
    }
    static constexpr int Shift=22;
    static int bound(int x,int scale){
        // The inverse table is Q22 for coordinates in sixteenths.
        // Multiply by 96 (=3*32) using a product bounded by the face.
        int p=Half+((3*x*scale+(1<<20))>>21);
        return p<0?0:p>N?N:p;
    }
    int reciprocal(int z)const{return inv[(z+8)>>4];}
    static int range(int d){
        if(d<=2048)return d>>4;
        if(d<=8192)return 96+(d>>6);
        return 216+(d>>10);
    }
#ifdef FEZ_FULL
    __attribute__((noinline,optimize("O2")))
#endif
    void cast(int k,unsigned id){
        auto& f=list[id];
        int code=sampleAxis(f);
        if(code<0){f.axis|=16;return;}
        int n=code&3,a=k==2?0:k+1,b=3-a-k;
        int z=f.center[k],side=z<0?-1:1;
        int d=z*side,i=f.center[a],j=f.center[b];
        int r=n==k?0:128,du=n==a?0:128,dv=n==b?0:128;
        if(d+r<65||abs(i)-du>d+r||abs(j)-dv>d+r)return;
        if(d-r<=72){
            f.axis|=16;
            return;
        }
        int lo=d-r,hi=d+r;
        int left=reciprocal(lo),right=reciprocal(hi);
        auto lower=[&](int x){return bound(x,x<0?left:right);};
        auto upper=[&](int x){return bound(x,x<0?right:left);};
        int x0=lower(i-du),x1=upper(i+du);
        int y0=lower(j-dv),y1=upper(j+dv);
        if(x0>=x1||y0>=y1)return;
        int base=z<0?Area:0;
        auto target=z<0?owner:depth;
        auto map=distance+base;
        auto material=partial.get(atlas,f.texture);
        const uint8_t* bits=material?material->indices:nullptr;
        if(n==k){
            // The projected X coordinate is shared by every row. Decode
            // the axis permutation and reflections once, not per hit.
            uint8_t part[N];
            const bool swap=code&4;
            int xm=swap?16:1,ym=swap?1:16;
            int flipX=code&(swap?16:8)?15:0;
            int flipY=code&(swap?8:16)?15:0;
            int first=x1,last=x0;
            for(int x=x0;x<x1;++x){
                int u=((2*x+1-N)*d/N-i+128)>>4;
                if(unsigned(u)>15)continue;
                part[x]=(u^flipX)*xm;
                if(x<first)first=x;
                last=x+1;
            }
            if(first>=last)return;
            int metric=range(d);
            // The same texture row frequently covers several rows of
            // the cube map near the eye. Keep only its non-empty runs.
            if(bits&&y1-y0>=32){
                uint8_t ranges[16];
                int seen=-1,runs=0;
                for(int y=y0;y<y1;++y){
                    int v=((2*y+1-N)*d/N-j+128)>>4;
                    if(unsigned(v)>15)continue;
                    if(v!=seen){
                        seen=v;runs=0;
                        int off=(v^flipY)*ym;
                        bool active=false;
                        for(int x=first;x<last;++x){
                            int nibble=part[x]+off;
                            bool solid=(bits[nibble>>1]>>((nibble&1)*4))&15;
                            if(solid!=active){ranges[runs++]=x;active=solid;}
                        }
                        if(active)ranges[runs++]=last;
                    }
                    for(int i=0;i<runs;i+=2){
                        int right=y*N+ranges[i+1];
                        for(int u=y*N+ranges[i];u<right;++u)if(map[u]>=metric){
                            map[u]=metric;target[u]=id;
                        }
                    }
                }
                return;
            }
            for(int y=y0;y<y1;++y){
                int v=((2*y+1-N)*d/N-j+128)>>4;
                if(unsigned(v)>15)continue;
                int off=(v^flipY)*ym;
                auto row=bits?bits+off/2:nullptr;
                if(!swap&&row&&!(row[0]|row[1]|row[2]|row[3]|row[4]|row[5]|row[6]|row[7]))continue;
                for(int x=first;x<last;++x){
                    int at=N*y+x;
                    if(map[at]<metric)continue;
                    int nibble=part[x]+off;
                    if(bits&&!(bits[nibble>>1]>>((nibble&1)*4)&15))continue;
                    map[at]=metric;target[at]=id;
                }
            }
        }else{
            // A perpendicular face has one depth and one fixed texel
            // coordinate for each entire scanline (or column).
            bool column=n==a;
            int start=column?x0:y0,stop=column?x1:y1;
            int first=column?y0:x0,last=column?y1:x1;
            int offset=column?j:i;
            unsigned delta=abs(column?i:j);
            bool horizontal=column!=bool(code&4);
            int step=horizontal?1:16;
            int flip=code&(horizontal?8:16)?15:0;
            int other=code&(horizontal?16:8)?15:0;
            for(int w=start;w<stop;++w){
                int dep=int(delta*3*inv[abs(2*w+1-N)]>>16);
                if(dep<lo||dep>hi)continue;
                int fixed=(side*dep-z+128)>>4;
                if(unsigned(fixed)>15)continue;
                int metric=range(dep);
                int at=column?N*first+w:N*w+first;
                int stride=column?N:1;
                int off=(fixed^other)*(17-step);
                int q0=(2*first+1-N)*dep;
                // Fold the signed division and the trixel width into a
                // single non-negative coordinate. The extra N-1 retains
                // truncation towards zero on the negative half of the ray.
                int origin=(offset-128)*N;
                int low=origin-(offset<=128?N-1:0);
                int high=origin+N*256-(offset<=-128?N-1:0);
                int length=last-first;
                if(q0>=high||q0+2*dep*(length-1)<low)continue;
                if(dep<=2048){
                    // The rounded-up reciprocal never underestimates
                    // floor(delta / (2*dep)) and has <1 sample of error.
                    auto edge=[&](int limit){
                        unsigned delta=unsigned(limit-q0);
                        int q=int((delta*unsigned(inv[dep]+1))>>23);
                        return q+int(q*2*dep<int(delta));
                    };
                    if(q0+2*dep*(length-1)>=high)length=edge(high);
                    if(q0<low){
                        int advance=edge(low);
                        q0+=advance*2*dep;at+=advance*stride;length-=advance;
                    }
                }
                for(int q=0;q<length;++q,at+=stride,q0+=2*dep){
                    if(map[at]<metric)continue;
                    unsigned u=q0-origin+(q0<0?N-1:0);
                    if(u>=N*256u)continue;
                    int var=trixel(u);
                    int nibble=off+(var^flip)*step;
                    if(bits&&!(bits[nibble>>1]>>((nibble&1)*4)&15))continue;
                    map[at]=metric;target[at]=id;
                }
            }
        }
    }
    static int trixel(unsigned u){
        // For u < 256*N, the excess of the rounded-up reciprocal
        // changes the product by less than one unit of the numerator.
        constexpr unsigned divisor=16*N,one=1u<<27,scale=(one+divisor-1)/divisor;
        static_assert((scale*divisor-one)*256ull*N<one&&scale*256ull*N<(1ull<<32));
        return int((u*scale)>>27);
    }
    // After resolving all winners the end of the positive-face buffer
    // can hold one maximum per 8x8 tile on both sides. A lower maximum
    // proves no sample in the rectangle can meet either depth test.
    static constexpr int Blocks=N/8;
    uint8_t* tops(){return reinterpret_cast<uint8_t*>(depth+Area);}
    static_assert(Area+Blocks*Blocks<=DepthWords);
    void indexDepth(){
        auto summaries=tops();
        for(int y=0;y<2*N;y+=8)for(int x=0;x<N;x+=8){
            unsigned high=0;
            for(int j=0;j<8;++j){
                auto in=distance+N*(y+j)+x;
                for(int q=0;q<8;++q)if(in[q]>high)high=in[q];
                if(high==255)break;
            }
            *summaries++=high;
        }
    }
    bool nearSolid(int base,int l,int t,int r,int b,unsigned cutoff){
        auto row=tops()+(base?Blocks*Blocks:0)+t/8*Blocks;
        int x0=l/8,x1=(r+7)/8;
        for(int y=t&~7;y<b;y+=8,row+=Blocks)
            for(int x=x0;x<x1;++x)if(row[x]>=cutoff)return false;
        return true;
    }
    // Each byte holds one distance. Count four unsigned comparisons
    // without borrowing from neighbouring samples. A row outside the
    // rectangle is never read, even at a partial word on the right.
    static unsigned passing(unsigned values,int limit,unsigned bias){
        constexpr unsigned top=0x80808080u;
        unsigned hit=(values&~top)+bias;
        return ((limit&128)?values&hit:values|hit)&top;
    }
    bool reaches(int base,int l,int t,int r,int b,int threshold,int need)const{
        int width=r-l;
        if(width<=0||b<=t)return false;
        int prefix=(4-(l&3))&3;
        unsigned bias=0x80808080u-(threshold&127)*0x01010101u;
        int words=width>=8?(width-prefix)/4:0;
        int tail=words?prefix+4*words:0;
        for(int y=t;y<b;++y){
            auto row=distance+base+N*y+l;
            if(words){
                for(int x=0;x<prefix;++x)if(row[x]>=threshold&&!--need)return true;
                auto in=static_cast<const uint8_t*>(__builtin_assume_aligned(row+prefix,4));
                unsigned count=0;
                for(int i=0;i<words;++i){
                    unsigned word;__builtin_memcpy(&word,in+4*i,4);
                    unsigned flags=passing(word,threshold,bias);
                    count+=flags>>7;
                }
                // A row has at most 192 samples. No carry can escape.
                need-=int((count*0x01010101u)>>24);
                if(need<=0)return true;
            }
            for(int x=tail;x<width;++x)if(row[x]>=threshold&&!--need)return true;
            if(need>(b-y-1)*width)return false;
        }
        return false;
    }
#ifdef FEZ_FULL
    __attribute__((noinline,optimize("O2")))
#endif
    void hint(int k,unsigned id){
        auto& f=list[id];
        int code=sampleAxis(f);
        if(code<0){f.axis|=16;return;}
        int n=code&3,a=k==2?0:k+1,b=3-a-k;
        int z=f.center[k],d=abs(z),i=f.center[a],j=f.center[b];
        int r=n==k?0:128,du=n==a?0:128,dv=n==b?0:128;
        if(d+r<65||abs(i)-du>d+r||abs(j)-dv>d+r||d-r<=72)return;
        int lo=d-r,hi=d+r;
        int left=reciprocal(lo),right=reciprocal(hi);
        auto lower=[&](int x){return bound(x,x<0?left:right);};
        auto upper=[&](int x){return bound(x,x<0?right:left);};
        int x0=lower(i-du-24),x1=upper(i+du+24);
        int y0=lower(j-dv-24),y1=upper(j+dv+24);
        if(x0>0)--x0;
        if(y0>0)--y0;
        if(x1<N)++x1;
        if(y1<N)++y1;
        int base=z<0?Area:0;
        if(nearSolid(base,x0,y0,x1,y1,range(lo-16)))return;
        // Thin rails can fall between adjacent ray centres. Where most
        // samples behind the real footprint are at least half a block
        // farther away, rank the detail alongside a one-sample hit.
        int u0=lower(i-du),u1=upper(i+du);
        int v0=lower(j-dv),v1=upper(j+dv);
        if(u1==u0){if(u0>0)--u0;if(u1<N)++u1;}
        if(v1==v0){if(v0>0)--v0;if(v1<N)++v1;}
        int need=((u1-u0)*(v1-v0)+1)>>1;
        if(reaches(base,u0,v0,u1,v1,range(d+128),need))f.axis|=8;
        else if(reaches(base,x0,y0,x1,y1,range(lo-16),1))f.axis|=4;
    }
    // Consecutive runs first along V, then along U for equal heights.
    // The hash is just a shortcut to a possible neighbour. Colliding
    // keys can cost a join but must never cost a piece of the level.
    void merge(int along){
        scanline::fill(owner,0xffffffff,128);
        unsigned kept=0;
        for(unsigned j=0;j<count;++j){
            if(!(j&2047))service();
            auto f=list[j];
            int k=f.plane(),a=k+along;if(a>=3)a-=3;
            int b=3-a-k;
            // Clipping a long strip and its separate neighbours can
            // round a common edge to two different LCD coordinates.
            // Keep the original shared vertices around the eye.
            if(!f.object&&!f.facing()&&
               (abs(f.center[0])>640||abs(f.center[1])>640||abs(f.center[2])>640)){
                unsigned hash=(f.texture*1009u+f.center[b]*123u+f.center[k]*37u+f.object*31u+k);
                auto& slot=owner[(hash^(hash>>15))&32767];
                if(slot<kept){
                    auto& q=list[slot];
                    int length=along==1?q.tilesU():q.tilesV();
                    if(q.plane()==k&&q.object==f.object&&q.texture==f.texture&&
                       q.center[b]==f.center[b]&&q.center[k]==f.center[k]&&
                       (along==2||q.tilesV()==f.tilesV())&&
                       length<16&&q.center[a]+128*(length+1)==f.center[a]){
                        q.center[a]+=128;
                        auto rank=(q.axis<f.axis?q.axis:f.axis)&0xe000;
                        q.axis=rank|((q.axis&8191)+(along==1?4:256));
                        continue;
                    }
                }
                slot=kept;
            }
            list[kept++]=f;
        }
        count=kept;
    }
    void prioritize(){
        for(int i=1;i<=2048;++i)inv[i]=((1<<Shift)+i/2)/i;
        for(int pass=0;pass<3;++pass){
            int a=(pass+1)%3,b=(pass+2)%3;
            scanline::fill(distance,0xffffffff,(Area*2)/512);
            for(unsigned id=0;id<count;++id){
                if(!(id&511))service();
                auto& f=list[id];
                if(f.facing()||f.axis>=Fixed)continue;
                if(f.band()){f.axis|=4;continue;}
                int d=abs(f.center[pass])+256;
                if(d>=abs(f.center[a])&&d>=abs(f.center[b]))cast(pass,id);
            }
            service();
            for(int i=0;i<2*Area;++i)if(distance[i]!=255){
                auto& f=list[i<Area?depth[i]:owner[i-Area]];
                if((f.axis&255)<16)f.axis+=8;
            }
            indexDepth();
            for(unsigned id=0;id<count;++id){
                if(!(id&1023))service();
                // Stored grades bypass the live hit counters. In particular
                // bits 2..5 must stay clear until merge() counts repeats.
                if((list[id].axis&(Fixed|255))>=4)continue;
                auto& f=list[id];
                int d=abs(f.center[pass])+256;
                if(d>=abs(f.center[a])&&d>=abs(f.center[b]))hint(pass,id);
            }
        }
        for(unsigned i=0;i<count;++i){
            auto& a=list[i].axis;
            if(a&Fixed){a&=~Fixed;continue;}
            int hits=a&255;
            unsigned rank=tier(hits>=16?0:hits>=8?1:hits>=4?2:3);
            rank=guided(rank,a);
            // The edge of the current platform may look into the
            // entire shaft. Give its local faces priority even if
            // an incomplete atlas made a hole appear opaque.
            const auto& f=list[i];
            if(!atlas&&!partial.data&&abs(f.center[0])<=1024&&
               abs(f.height())<=1024&&abs(f.center[2])<=1024)rank=0;
            a=(a&195)|(rank<<ShiftGrade);
        }
    }
    // A long merged ledge covers many more trixels than a texture
    // with sparse decoration. Resolve ties inside a visibility pass
    // in favour of the ledge. This also applies inside the first
    // pass when the silhouette alone exceeds the vertex budget.
    static bool sparse(const Pattern& tex){
        auto words=reinterpret_cast<const uint32_t*>(tex.indices);
        unsigned hits=0;
        for(int i=0;i<32;++i){
            unsigned bits=words[i];
            bits|=bits>>2;
            bits=(bits|(bits>>1))&0x11111111;
            hits+=(bits&0x01010101)+((bits>>4)&0x01010101);
        }
        // Each byte holds at most 64. Fold the four independent sums.
        hits+=hits>>16;
        return (hits&255)+((hits>>8)&255)<64;
    }
    int bias(const Face& f,uint8_t* known)const{
        if(abs(f.center[0])<1536&&abs(f.height())<1536&&abs(f.center[2])<1536)return 0;
        unsigned id=f.texture;
        if(!known[id]){
            auto tex=partial.get(atlas,id);
            known[id]=tex&&sparse(*tex)?2:1;
        }
        unsigned area=f.tilesU()*f.tilesV();
        int weight=area>4?4:int(area)-1;
        return (known[id]==2?4:0)-weight*2;
    }
    unsigned build(unsigned* cuts,const uint8_t* order,const uint8_t* guide=nullptr){
        // The dynamic cubemap needs the guide buffer as scratch. Carry
        // the advisory priority in unused bits of the unmerged face.
        if(guide)for(unsigned j=0;j<count;++j){
            auto& f=list[j];
            if(guide[j]>=4||f.object||f.facing())continue;
            if(abs(f.center[0])<1024&&abs(f.center[1])<1024&&abs(f.center[2])<1024)continue;
            f.axis|=Primary<<guide[j];
        }
        if(order){
            unsigned moving=0;
            for(unsigned i=0;i<count;++i){
                if(order[i]==Mobile)++moving;
            }
            if(moving>128){
                for(unsigned i=0;i<count;++i)if(order[i]!=Mobile)list[i].axis|=(order[i]<<ShiftGrade)|Fixed;
                prioritize();
            }else{
                for(unsigned i=0;i<count;++i)if(order[i]!=Mobile)list[i].axis|=order[i]<<ShiftGrade;
            }
        }else prioritize();
        merge(2);merge(1);
        service();
        // Pages must cover compact volumes even when the source has
        // separate batches for +X, -X, +Z, -Z, floors and ceilings.
        // Reuse the completed visibility map for a stable Morton sort.
        auto starts=reinterpret_cast<uint16_t*>(distance);
        // Texture numbers fit the 16K page space. The permutation
        // buffer is free until every face has its final sort key.
        static_assert(LensPatterns<=16384);
        auto known=reinterpret_cast<uint8_t*>(depth);
        scanline::fill(known,0,16384/512);
        static_assert(Groups*4096*2<=Area*2);
        scanline::fill(starts,0,Groups*16);
        // Keep the 4-block cells and their draw order around the eye.
        // On tall shafts most faces can fall outside this window and
        // collapse into the same row. Only then fit all 16 cells to
        // the scene bounds, including the vertical band.
        unsigned outside=0;
        for(unsigned j=0;j<count;++j)
            outside+=unsigned(list[j].height()+8192)>=16384;
        bool shaft=outside*2>count;
        int lo[3]{},hi[3]{};
        if(shaft)for(unsigned j=0;j<count;++j){
            auto& f=list[j];
            for(int k=0;k<3;++k){
                int v=k==1?f.height():f.center[k];
                if(v<lo[k])lo[k]=v;
                if(v>hi[k])hi[k]=v;
            }
        }
        unsigned scale[3];
        if(shaft)for(int k=0;k<3;++k)scale[k]=(16u<<20)/(hi[k]-lo[k]+1);
        auto part=[&](int x,int k){
            static constexpr unsigned code[16]={0,1,8,9,64,65,72,73,512,513,520,521,576,577,584,585};
            if(shaft)return code[(unsigned(x-lo[k])*scale[k])>>20];
            x=(x>>10)+8;
            return code[x<0?0:x>15?15:x];
        };
        for(unsigned j=0;j<count;++j){
            auto& f=list[j];
            auto weight=bias(f,known);
            unsigned rank=f.axis>>ShiftGrade;
            // A moving model can expose a whole face between samples.
            // Its unmerged outlines keep the ordinary sparse bias.
            // Allow solid tiles into the secondary visibility pass.
            if(rank==5&&f.model()&&weight==0)rank=4;
            // Long, well-covered strips can support a large part of
            // the skyline. Keep overlapping runs of three tiles and
            // nested runs of five alongside the primary shell.
            if((rank==1&&weight<=-4)||(rank==2&&weight==-8))rank=0;
            unsigned key=rank*4096+part(f.center[0],0)+2*part(shaft?f.height():f.center[1],1)+4*part(f.center[2],2);
            owner[j]=key;++starts[key];
            f.axis=(f.axis&4095)|(unsigned(weight)<<12);
        }
        unsigned run=0;
        for(unsigned g=0;g<Groups;++g){
            for(unsigned k=g*4096;k<(g+1)*4096;++k){
                unsigned n=starts[k];starts[k]=run;run+=n;
            }
            cuts[g]=run;
        }
        for(unsigned j=0;j<count;++j)depth[j]=starts[owner[j]]++;
        for(unsigned j=0;j<count;++j){
            while(depth[j]!=j){
                unsigned a=depth[j];
                auto f=list[a];list[a]=list[j];list[j]=f;
                depth[j]=depth[a];depth[a]=a;
            }
        }
        service();
        return count;
    }
};
}

#ifdef FEZ_FULL
#pragma GCC pop_options
#endif
