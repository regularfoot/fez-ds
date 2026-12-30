// Included beside byLeftEdge in the generated DS simulation. Contacts
// have finite coordinates. The integer keys preserve float ordering on
// ARM9, including the equality of -0 and +0. Leave all remaining ties
// to the donor's comparison (surface, thickness, flags, and so on).
inline int contactKey(float value) {
    unsigned bits;
    __builtin_memcpy(&bits,&value,sizeof bits);
    return bits>>31 ? -int(bits&0x7fffffffu) : int(bits);
}
// Projection comparison
inline bool beforeContact(const Platform& a,const Platform& b) {
    return byLeftEdge(&a,&b)<0;
}

// Platforms between the displaced objects are already ordered. Merge
// these runs by 16-bit index, then permute each 28-byte record only once.
// The depth buffer is idle during simulation and cleared on every repaint.
static bool orderContacts(Platform* list,unsigned count) {
    if (!projectionOrder || count<2 || count>(OrderWords-1)/3) return false;
    auto* a=projectionOrder;
    auto* b=a+count;
    auto* runs=b+count;
    unsigned groups=1;
    runs[0]=0;a[0]=0;
    for (unsigned i=1;i<count;++i) {
        a[i]=i;
        if (beforeContact(list[i],list[i-1])) runs[groups++]=i;
    }
    runs[groups]=count;
    if (groups==1) return true;
    while (groups>1) {
        unsigned next=0;
        for (unsigned r=0;r<groups;r+=2) {
            unsigned i=runs[r],m=runs[r+1],end=r+2<groups ? runs[r+2] : count;
            runs[next++]=i;
            unsigned j=m,k=i;
            while (i<m && j<end)
                b[k++]=beforeContact(list[a[j]],list[a[i]]) ? a[j++] : a[i++];
            while (i<m) b[k++]=a[i++];
            while (j<end) b[k++]=a[j++];
        }
        groups=next;runs[groups]=count;
        auto* temp=a;a=b;b=temp;
    }
    for (unsigned i=0;i<count;++i) {
        if (a[i]==i) continue;
        Platform saved=list[i];
        unsigned j=i;
        while (a[j]!=i) {
            unsigned k=a[j];a[j]=j;
            list[j]=list[k];j=k;
        }
        a[j]=j;list[j]=saved;
    }
    return true;
}

// All changed entries are shape contacts, and every copy of each
// changed shape participates. Distinct shape numbers cannot compare
// equal (the shape is part of flags). Sort the changed subsequence
// stably, then merge it in both directions with the unchanged one.
// Each pass only touches the clean platforms crossed by a moved one.
#ifdef FEZ_DS_SPLIT
static bool repairContacts(Room& room,unsigned view,ContactBands& bands,
                           uint32_t* moved,unsigned count) {
    auto range=room.views[view];
    unsigned first=room.movingRange[view],end=room.movingRange[view+1];
    if(!projectionOrder||!count||count>BodySlice::Capacity||range.count<256||
       room.rotatingStart[view]!=end)return false;
    auto* p=room.platforms.data;
    auto* ids=room.movable.data;
    bool active=bands.base==p+range.first;
    invalidateLiftContacts();
    for(unsigned i=1;i<count;++i){
        if(!beforeContact(p[moved[i]],p[moved[i-1]]))continue;
        Platform item=p[moved[i]];
        unsigned j=i;
        do{p[moved[j]]=p[moved[j-1]];--j;}
        while(j&&beforeContact(item,p[moved[j-1]]));
        p[moved[j]]=item;
    }
    if(active)for(unsigned i=0;i<count;++i)
        bands.expand(moved[i]-range.first,p[moved[i]]);
    for(int dir=-1;dir<=1;dir+=2){
        unsigned slot=dir<0?first:end-1;
        unsigned stop=dir<0?range.first:range.first+range.count-1;
        for(unsigned n=0;n<count;++n){
            auto& at=moved[dir<0?n:count-1-n];
            unsigned j=at;
            auto shift=[&](){return j!=stop&&dir*byLeftEdge(p+j,p+j+dir)>0;};
            if(!shift())continue;
            while(ids[slot]!=at)slot-=dir;
            unsigned dest=slot;
            Platform item=p[j];
            do{
                p[j]=p[j+dir];
                if(active)bands.rows[j-range.first]=bands.rows[j+dir-range.first];
                if(dest+dir>=first&&dest+dir<end&&ids[dest+dir]==j+dir){
                    ids[dest]=j;
                    dest+=dir;
                }
                j+=dir;
            }while(j!=stop&&dir*byLeftEdge(&item,p+j+dir)>0);
            p[j]=item;
            if(active)bands.expand(j-range.first,item);
            at=ids[dest]=j;
        }
    }
    return true;
}
#endif

// A pure vertical translation leaves the deck outline and the face
// metadata unchanged. Reuse an identical height across all four sides
// for this tick only. Preserve the pivot math and lift offset.
struct DeckHeight {
    int center=0,size=0,offset=-1,body=-1;
    float base=0,y=0;
    uint8_t row=0;
    void update(const BodyShape& s,const Body& b,const BodyPose& m,
                const float* offsets,Platform& p) {
        int c=contactKey(s.center.y),h=contactKey(s.size.y);
        if(body!=int(s.body)||center!=c||size!=h||offset!=p.motion){
            body=int(s.body); center=c; size=h; offset=p.motion;
            float pivot=(s.center.y-b.pivot.y)+b.pivot.y+m.displacement.y;
            base=pivot+fabsf(s.size.y)*.5f;
            y=base+offsets[p.motion];
            row=uint8_t(ContactBands::quarter(y));
        }
        p.base=base;
        p.y=y;
    }
};
