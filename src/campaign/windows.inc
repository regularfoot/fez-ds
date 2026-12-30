void ContactBands::select(const Platform* platforms,unsigned size) {
    if (platforms==base && size==count) return;
    if (size<96 || size>Limit) {base=nullptr;count=0;return;}
    base=platforms;
    count=size;
    for (unsigned i=0;i<count;++i) expand(i,base[i]);
}

ContactBands::Range Supports::window(float lo,float hi,float low,float high) const {
    auto range=contacts(lo,hi);
    if(!bands || data!=bands->base || size!=bands->count || range.size<3 ||
       !(low>=-32768 && high<=32768 && high>=low))
        return {range.begin(),range.end(),nullptr,0,0};
    int a=ContactBands::quarter(low),b=ContactBands::quarter(high);
    const auto& cache=bands->local;
    auto* row=bands->rows+(range.data-data);
    if(range.size>=128 && cache.valid && cache.queued<=ContactBands::Nearby::Capacity &&
       cache.low<=a && cache.high>=b && range.begin()>=cache.start && range.end()<=cache.end)
        return {range.begin(),range.end(),row,unsigned(a),unsigned(b-a),data,cache.candidates};
    return {range.begin(),range.end(),row,
            unsigned(a),unsigned(b-a)};
}

// IEEE finite-value order, including equality of the two zeroes.
// The first and last column tests use exactly the donor's bounds.
static inline int columnKey(float value) {
    unsigned bits;
    __builtin_memcpy(&bits,&value,sizeof bits);
    return bits>>31 ? -int(bits&0x7fffffffu) : int(bits);
}

// Narrow repeated foot, ceiling and ledge rays inside the active
// projection. Keep raw platform pointers and the donor's traversal
// order. Never retain a copy of a moving lift's height.
void ContactBands::focus(const Supports& plane,float x,float y) {
    if(!base || base!=plane.data || plane.size!=count || count<256)return;
    if((local.valid||local.overflow) && columnKey(x)>=local.first && columnKey(x)<=local.last &&
       columnKey(y)>=local.bottom && columnKey(y)<=local.top)return;
    local.first=columnKey(x-1.25f);local.last=columnKey(x+1.25f);
    local.bottom=columnKey(y-1.25f);local.top=columnKey(y+2.f);
    local.used=0;
    local.valid=true;local.overflow=false;
    // Include every lift and moving shape in this interval even if it is
    // currently outside the height range. Its Y can change on each tick.
    // Deep stacked walls can put over 1,200 contacts in a column.
    // Coincident static faces compete on every ray, so retain the
    // foremost one of each class. Hash collisions only cost a miss.
    uint8_t prior[128]{};
    unsigned low=quarter(y-1.25f),span=quarter(y+2.f)-low;
    auto focus=plane.contacts(x-1.25f,x+1.25f);
    local.low=int(low);local.high=int(low+span);
    local.start=focus.begin();local.end=focus.end();local.queued=0;
    for(const auto& p:focus){
        // Reject entire storeys before evaluating a floating-point
        // bottom. Lifts can enter this band while the camera stands still.
        auto row=rows[&p-base];
        if(!p.motion&&!p.shape()&&uint8_t(row.top-low)>row.span+span)continue;
        // Preserve the full order for floor, wall and machinery tests.
        // Querying a smaller vertical window may reject more of these,
        // never the other way around. Dynamic rows are always listed.
        if(local.queued<Nearby::Capacity)local.candidates[local.queued]=uint16_t(&p-base);
        ++local.queued;
        if(!p.active()||columnKey(p.hi)<=local.first)continue;
        int bottom=0,top=0;
        if(!p.motion&&!p.shape()){
            bottom=columnKey(p.bottom());
            top=columnKey(p.kind==1 && (p.surface&footing::Buried)?p.y-.5f:p.y);
            if(bottom>local.top||top<=local.bottom)continue;
            unsigned h=unsigned(columnKey(p.lo))*0x9e3779b1u+unsigned(top)*0x7f4a7c15u;
            h=(h>>25)^unsigned(p.thin());
            unsigned prev=prior[h];
            if(prev){
                auto& cell=local.cells[prev-1];
                auto& q=*cell.face;
                if(bottom==cell.bottom&&top==cell.top&&columnKey(q.lo)==columnKey(p.lo)&&
                   columnKey(q.hi)==columnKey(p.hi)&&q.thin()==p.thin()){
                    int front=columnKey(p.front());
                    if(front>cell.front){cell.face=&p;cell.front=front;}
                    continue;
                }
            }
            prior[h]=uint8_t(local.used+1);
        }
        if(local.used==Nearby::Capacity){local.valid=false;local.overflow=true;return;}
        local.cells[local.used++]={&p,bottom,top,columnKey(p.front())};
    }
    if(local.queued<=Nearby::Capacity)local.candidates[local.queued]=0xffff;
}

const Platform* ContactBands::ray(float x,float y,float maxWidth) const {
    int u=columnKey(x),v=columnKey(y),lo=columnKey(x-maxWidth);
    const Platform *solid=nullptr,*thin=nullptr;
    int bestSolid=0,bestThin=0;
    for(unsigned i=0;i<local.used;i++){
        auto& cell=local.cells[i];
        auto& p=*cell.face;
        if(columnKey(p.lo)<lo||columnKey(p.lo)>u||columnKey(p.hi)<=u)continue;
        if(p.motion||p.shape()){
            if(y>=p.y||y<p.bottom()||(p.kind==1&&(p.surface&footing::Buried)&&y>=p.y-.5f))continue;
        }else if(v<cell.bottom||v>=cell.top)continue;
        if(p.thin()){
            if(!thin||cell.front>bestThin||(cell.front==bestThin && &p<thin)){bestThin=cell.front;thin=&p;}
        }else if(!solid||cell.front>bestSolid||(cell.front==bestSolid && &p<solid)){bestSolid=cell.front;solid=&p;}
    }
    return solid?solid:thin;
}

