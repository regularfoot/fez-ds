    struct ScrollState {
        int x,y;
        unsigned prefix,origin;
        // Only a handful of stamps move in MINE_WRAP. Keep the exact
        // projected offsets, including signed depth, beside visibility.
        // On a change, repaint the old AND new bounds in stamp order.
        struct Shift {int id,x,y,z;};
        struct Visibility {
            unsigned bits[16],count;
            Shift offsets[4];
            bool hidden(unsigned id)const{return bits[id>>5]&(1u<<(id&31));}
            void hide(unsigned id){bits[id>>5]|=1u<<(id&31);}
            Shift shift(unsigned id)const{
                for(unsigned i=0;i<count;++i)if(unsigned(offsets[i].id)==id)return offsets[i];
                return {};
            }
        } state;
        struct Damage {
            int l=ScrollLayer::W,t=ScrollLayer::H,r=0,b=0;
            void include(int x,int y){
                if(x<=-32||y<=-32||x>=ScrollLayer::W||y>=ScrollLayer::H)return;
                if(l>x)l=x;
                if(t>y)t=y;
                if(r<x+32)r=x+32;
                if(b<y+32)b=y+32;
            }
        };
        void changes(const Visibility& next,Damage& rect,unsigned count)const{
            for(unsigned n=0;n<count;++n){
                auto& s=bank.tiles()[n];if(!s.object)continue;
                auto a=state.shift(s.object),b=next.shift(s.object);
                bool was=state.hidden(s.object),now=next.hidden(s.object);
                if(was==now&&a.x==b.x&&a.y==b.y&&a.z==b.z)continue;
                if(!was)rect.include(s.x-x+a.x,s.y-y+a.y);
                if(!now)rect.include(s.x-x+b.x,s.y-y+b.y);
            }
        }
    } scroll{};
    bool wallState(const Game& g,ScrollState::Visibility& state)const{
        const auto& r=g.room();
        if(r.bodyCount>512-Dynamic||g.warp.angle||g.warp.raised||
           !stationary(ObjectPose(g,LesserGate).displacement))return false;
        for(unsigned j=0;j<r.bodyCount;j++){
            auto& m=g.machines.poses[j];
            if(m.hidden)state.hide(Dynamic+j);
            else if(!stationary(m.angle))return false;
            else if(!stationary(m.displacement)){
                if(state.count==4)return false;
                auto p=m.displacement;
                state.offsets[state.count++]={int(Dynamic+j),across(p),-px(p.y),z(p)};
            }
        }
        return true;
    }
    template<class T> static inline void spanCopy(T* dst,const T* src,unsigned n){
        if(uintptr_t(dst)&2){*dst++=*src++;--n;}
        if(!n)return;
        if(!(uintptr_t(src)&2)){memcpy(dst,src,2*n);return;}
        // Both arrays start and end on a whole word. An odd source
        // index guarantees one preceding halfword. The final unpaired
        // halfword (if present) is copied separately.
        auto in=reinterpret_cast<const unsigned*>(src-1);
        auto out=reinterpret_cast<unsigned*>(dst);
        unsigned prev=*in++;
#if defined(FEZ_FULL) && defined(__arm__)
        // The input lies half a word out of phase. Carry its last
        // halfword in r2, without issuing unaligned ARM9 loads.
        if(n>=8){
            unsigned count=n>>3;
            asm volatile(
                "mov r2, %[carry]\n"
                "1: ldmia %[in]!, {r3-r6}\n"
                "mov r2, r2, lsr #16\n orr r2, r2, r3, lsl #16\n"
                "mov r3, r3, lsr #16\n orr r3, r3, r4, lsl #16\n"
                "mov r4, r4, lsr #16\n orr r4, r4, r5, lsl #16\n"
                "mov r5, r5, lsr #16\n orr r5, r5, r6, lsl #16\n"
                "stmia %[out]!, {r2-r5}\n"
                "mov r2, r6\n subs %[count], %[count], #1\n bne 1b\n"
                "mov %[carry], r2\n"
                :[in]"+&r"(in),[out]"+&r"(out),[carry]"+&r"(prev),[count]"+&r"(count)
                ::"r2","r3","r4","r5","r6","cc","memory");
        }
        unsigned tail=(n&7)/2;
#else
        unsigned tail=n/2;
#endif
        for(unsigned i=0;i<tail;i++){
            unsigned next=*in++;
            out[i]=(prev>>16)|(next<<16);
            prev=next;
        }
        if(n&1)dst[n-1]=src[n-1];
    }
    __attribute__((noinline)) bool buildScroll(const Game& g,ScrollLayer& layer,unsigned count,bool walls,int sourceY,unsigned start,unsigned rows,int leftEdge=0,int rightEdge=ScrollLayer::W){
        constexpr int W=ScrollLayer::W;
        auto& m=scroll;
        constexpr unsigned S=ScrollLayer::Step;
        m.prefix=0;
        if(leftEdge==0&&rightEdge==W)
            memset(layer.depth+start*W,0x80,sizeof(layer.depth[0])*W*rows);
        else for(unsigned y=start;y<start+rows;++y)
            memset(layer.depth+y*W+leftEdge,0x80,sizeof(layer.depth[0])*(rightEdge-leftEdge));
        ScrollState::Shift shift{};
        unsigned last=~0u;
        bool visible=true;
        for(unsigned n=0;n<count;n++){
            auto& t=bank.tiles()[n];
            if(t.object&&!walls)break;
            if(last!=t.object){
                last=t.object;
                if(last>=Dynamic){
                    if(last>=Dynamic+g.room().bodyCount)return false;
                    visible=!m.state.hidden(last);
                    shift=m.state.shift(last);
                }else if(last){
                    shift={};visible=true;
                    ObjectPose pose(g,last);
                    if(last!=LesserGate||!pose.visible||pose.rotated()||!stationary(pose.displacement))return false;
                }
            }
            m.prefix=n+1;
            if(!visible)continue;
            int u=t.x-m.x+shift.x,v=t.y-sourceY+shift.y;
            if(u<=leftEdge-32||v<=-32||u>=rightEdge||v>=int(rows))continue;
            unsigned slot=bank.tileSlot(n);
            auto& tile=bank.pool[slot];
            if(bank.ids[slot]!=n){
                if(!turns::tileDecode(bank.compressed(t,tiles.input),t.bytes,(uint8_t*)&tile,sizeof tile))fault(9);
                bank.ids[slot]=n;
                bank.opaqueRows[slot]=solidRows(tile,&bank.usedRows[slot]);
            }
            int l=u<leftEdge?leftEdge-u:0,r=u>rightEdge-32?rightEdge-u:32;
            for(int j=v<0?-v:0;j<32&&v+j<int(rows);j++){
                if(!(bank.usedRows[slot]&(1u<<j)))continue;
                auto src=tile.colors+32*j;
                auto z=tile.depth+16*(j>>1);
                unsigned k=(start+j+v)*W+u+l;
                for(int i=l;i<r;i++,k++){
                    if(!src[i]||z[i>>1]+shift.z<layer.depth[k])continue;
                    layer.ink[k]=src[i];layer.depth[k]=z[i>>1]+shift.z;
                }
            }
        }
        if(!m.prefix)return false;
        unsigned runs=0;
        for(unsigned y=start;y<start+rows;y++){
            auto base=(y/S)*ScrollLayer::Group;
            if(y%S==0)runs=base;
            auto at=y+y/S;
            layer.start[at]=runs;
            auto in=layer.depth+y*W;
            for(unsigned x=0;x<W;){
                if(in[x]==int16_t(0x8080)){x++;continue;}
                unsigned l=x++;
                while(x<W&&in[x]!=int16_t(0x8080))++x;
                if(runs>=base+ScrollLayer::Group)return false;
                layer.range[runs++]={uint16_t(l),uint16_t(x)};
            }
            layer.start[at+1]=runs;
        }
        return true;
    }
    __attribute__((noinline)) unsigned pan(const Game& g,unsigned count){
        bool walls=g.location==AreaMineWrap;
        ScrollState::Damage rect;
        auto& m=scroll;
        if(walls){
            ScrollState::Visibility fresh{};
            if(!wallState(g,fresh)){bank.scrollReady=false;return 0;}
            // Chest lids, doors and non-body objects are outside the
            // destruction list. Recheck them on each use.
            if(g.effect!=Reward::None||g.phase!=Playing){bank.scrollReady=false;return 0;}
            for(unsigned j=0;j<g.room().info.portals;j++)
                if(g.unlocked(j))fresh.hide(j+1);
            if(memcmp(&fresh,&m.state,sizeof fresh)){
                if(bank.scrollReady)m.changes(fresh,rect,count);
                m.state=fresh;
            }
        }
        auto& layer=*reinterpret_cast<ScrollLayer*>(bank.area+bank.limit);
        constexpr unsigned H=ScrollLayer::H,S=ScrollLayer::Step;
        if(bank.scrollReady&&rect.l<rect.r){
            // Run indices have one sentinel per group of scanlines. The
            // strip can cross the end of the circular buffer after a lift.
            int y=rect.t<0?0:rect.t&~int(S-1);
            int end=rect.b>int(H)?H:(rect.b+S-1)&~(S-1);
            int l=rect.l<0?0:rect.l;
            int r=rect.r>ScrollLayer::W?ScrollLayer::W:rect.r;
            while(y<end){
                int row=(m.origin+y)&(H-1);
                int how=end-y;
                if(row+how>int(H))how=int(H)-row;
                if(!buildScroll(g,layer,count,walls,m.y+y,row,how,l,r)){
                    bank.scrollReady=false;
                    break;
                }
                y+=how;
            }
        }
        int offset=top-m.y;
        if(!bank.scrollReady||unsigned(left-m.x)>64||unsigned(offset+int(S))>64+2*S){
            m.x=left-32;m.y=top-32;m.origin=0;
            bank.scrollReady=buildScroll(g,layer,count,walls,m.y,0,H);
        }else if(unsigned(offset)>64){
            // A vertical lift exposes just one new strip. Wrap colour,
            // signed depth and span indices together at the old edge.
            int delta=offset<0?-int(S):int(S);
            unsigned row=offset<0?(m.origin-S)&(H-1):m.origin;
            int first=offset<0?m.y-int(S):m.y+int(H);
            bank.scrollReady=buildScroll(g,layer,count,walls,first,row,S);
            m.origin=(m.origin+delta)&(H-1);
            m.y+=delta;
        }
        if(!bank.scrollReady)return 0;
        int x0=left-m.x;
        unsigned topRow=m.origin+(top-m.y);
        for(int y=0;y<192;y++){
            unsigned row=(y+topRow)&(H-1);
            unsigned at=row+row/S;
            for(unsigned i=layer.start[at];i<layer.start[at+1];i++){
                auto q=layer.range[i];
                int l=q.l<x0?x0:q.l,r=q.r>x0+256?x0+256:q.r;
                if(l>=r)continue;
                int off=row*ScrollLayer::W+l,k=256*y+l-x0;
                spanCopy(pixels+k,layer.ink+off,r-l);
                spanCopy(depth+k,layer.depth+off,r-l);
            }
        }
        return m.prefix;
    }
