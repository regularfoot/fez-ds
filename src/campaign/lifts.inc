// The DS keeps one active room. In VISITOR only 16 of 11,256 movable
// contacts are lifts. Keep the donor's full ordered list intact for
// articulated bodies and collect the small subset that uses offsets.
struct LiftContacts {
    static constexpr unsigned Capacity=1024;
    const Platform* source=nullptr;
    unsigned count=0;
    uint16_t indices[Capacity];
    // Order by motion, then by original list order. Only heights are
    // updated; the room's authoritative collision order never changes.
    uint16_t start[10];
    uint32_t last[9];
    bool complete=false;
    void update(Room& r) {
        auto movingEnd=[&](unsigned view){
#ifdef FEZ_DS_SPLIT
            return r.rotatingStart[view];
#else
            return r.movingRange[view+1];
#endif
        };
        unsigned n=0;
        for(unsigned v=0;v<4;++v)n+=movingEnd(v)-r.movingRange[v];
        if(n>24&&source!=r.platforms.data){
            source=r.platforms.data;
            count=0;
            complete=false;
            uint16_t sizes[9]{};
            for(unsigned v=0;v<4&&count<=Capacity;++v)
            for(unsigned k=r.movingRange[v];k<movingEnd(v);++k){
                auto i=r.movable[k];
                auto motion=r.platforms[i].motion;
                if(!motion)continue;
                if(i>65535||motion>8||r.platforms[i].shape()||++count>Capacity){
                    count=Capacity+1;break;
                }
                ++sizes[motion];
            }
            if(count<=Capacity){
                unsigned end=0;
                for(int j=1;j<=8;j++){start[j]=end;end+=sizes[j];sizes[j]=start[j];}
                start[9]=end;
                for(unsigned v=0;v<4;++v)
                for(unsigned k=r.movingRange[v];k<movingEnd(v);++k){
                    auto i=r.movable[k];auto id=r.platforms[i].motion;
                    if(id)indices[sizes[id]++]=uint16_t(i);
                }
            }
        }
        // Update the active height row when the trile moves. Exact
        // y is still read by the contact and wall solvers.
        ContactBands* bands=r.bands;
        unsigned first=bands&&bands->base?unsigned(bands->base-r.platforms.data):0;
        unsigned size=bands&&bands->base?bands->count:0;
        if(n>24&&count<=Capacity){
            for(unsigned motion=1;motion<=8;++motion){
                unsigned current;
                __builtin_memcpy(&current,&r.offsets[motion],sizeof current);
                if(complete&&last[motion]==current)continue;
                last[motion]=current;
                unsigned key=~0u;
                float y=0;
                uint8_t top=0;
                for(unsigned k=start[motion];k<start[motion+1];++k){
                    unsigned index=indices[k];
                    auto& p=r.platforms[index];
                    unsigned value;
                    __builtin_memcpy(&value,&p.base,sizeof value);
                    if(key!=value){
                        key=value;y=p.base+r.offsets[motion];
                        top=uint8_t(ContactBands::quarter(y));
                    }
                    p.y=y;
                    unsigned i=index-first;
                    if(i<size)bands->rows[i].top=top;
                }
            }
            complete=true;
            return;
        }
        for(unsigned v=0;v<4;++v)
        for(unsigned k=r.movingRange[v];k<movingEnd(v);++k){
            auto& p=r.platforms[r.movable[k]];
            if(p.motion){
                p.y=p.base+r.offsets[p.motion];
                unsigned i=r.movable[k]-first;
                if(i<size)bands->rows[i].top=uint8_t(ContactBands::quarter(p.y));
            }
        }
    }
};
static LiftContacts liftContacts;
void invalidateLiftContacts(){
    liftContacts.source=nullptr;
    for(auto& selection:recent)selection.id=0;
}
