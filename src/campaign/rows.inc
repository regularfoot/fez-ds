// DS broad phase. Keep the donor's pointers and left-to-right order.
// Store the top in quarter-block units modulo 256. At most 64 such
// units fit in the eight-bit height. Aliasing between storeys 64 blocks
// apart can only admit extra candidates. Exact tests still own contact.
struct Supports;
struct ContactBands {
    static constexpr unsigned Limit=17408;
    struct Row { uint8_t top,span; };
    const Platform* base=nullptr;
    unsigned count=0;
    Row rows[Limit];
    struct Nearby {
        struct Cell { const Platform* face; int bottom,top,front; };
        static constexpr unsigned Capacity=144;
        Cell cells[Capacity];
        uint16_t candidates[Capacity+1];
        unsigned queued;
        const Platform* start;
        const Platform* end;
        int low,high;
        int first,last,bottom,top;
        unsigned used;
        bool valid=false,overflow=false;
    } local;
    void focus(const Supports&,float x,float y);
    const Platform* ray(float x,float y,float maxWidth) const;
    void select(const Platform* platforms,unsigned size);
    static int quarter(float f) {
        // Exact floor(f*4) for the finite coordinates used by the
        // projection. A negative fraction must round down, even just
        // below a cell edge. The two signed zeroes map to the same row.
        uint32_t bits;
        __builtin_memcpy(&bits,&f,sizeof bits);
        unsigned exponent=(bits>>23)&255;
        if(exponent<125)return bits>0x80000000u?-1:0;
        if(exponent>=148)return int(f*4);
        unsigned m=(bits&0x7fffffu)|0x800000u;
        int shift=148-int(exponent);
        return bits>>31 ? -1-int((m-1)>>shift) : int(m>>shift);
    }
    void expand(unsigned i,const Platform& p) {
        // LiftContacts refreshes moving heights. syncBodies updates
        // this entry for a moved shape and invalidates on re-sort.
        local.valid=local.overflow=false;
        rows[i]={uint8_t(quarter(p.y)),uint8_t((p.height+3)/4)};
    }
    struct Range {
        const Platform* first;
        const Platform* last;
        const Row* rows;
        unsigned bottom,span;
        const Platform* origin=nullptr;
        const uint16_t* index=nullptr;
        struct Cursor {
            const Platform* p;
            const Row* row;
            const Range* range;
            const uint16_t* index;
            void nextIndex() {
                unsigned from=unsigned(p-range->origin);
                unsigned end=unsigned(range->last-range->origin);
                while(*index<from)++index;
                while(*index<end){
                    unsigned j=*index++,i=j-from;
                    if(uint8_t(row[i].top-range->bottom)>row[i].span+range->span)continue;
                    p+=i;row+=i;
                    return;
                }
                p=range->last;
            }
            void seek() {
                if(index){nextIndex();return;}
                if(!row)return;
                while(p!=range->last){
                    if(uint8_t(row->top-range->bottom)<=row->span+range->span)return;
                    ++p;++row;
                }
            }
            const Platform& operator*() const {return *p;}
            bool operator!=(const Platform* end) const {return p!=end;}
            void operator++() {
                ++p;
                if(row){++row;seek();}
            }
        };
        Cursor begin() const {
            Cursor it{first,rows,this,index};
            it.seek();
            return it;
        }
        const Platform* end() const {return last;}
    };
};
