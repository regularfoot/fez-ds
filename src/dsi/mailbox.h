#pragma once
// Do not try another medium after a failed SD mount. Slot-1 is
// permitted only when ARM7 explicitly reports the original DS mode.
enum { DS_SLOT=0x46534c31, DS_FAILED=0x46534631 };
enum { DS_READY=0x46534431, DS_ROM=1, DS_LOAD, DS_SAVE, DS_LANG_READ, DS_LANG_WRITE, DS_ZOOM_READ, DS_ZOOM_WRITE };
// Extended RAM is exclusively a destination for read-only room data.
// No high-memory address is valid for a profile or preference request.
static inline int storage_range(unsigned command,unsigned ptr,unsigned n,int twl){
    return (ptr>=0x02000000&&ptr<0x023fc000&&n<=0x023fc000-ptr)||
           (twl&&command==DS_ROM&&ptr>=0x02410000&&ptr<0x02800000&&n<=0x02800000-ptr);
}
typedef struct {
    unsigned ready, command, offset, buffer, length, success;
} StorageRequest;
#define STORAGE ((volatile StorageRequest*)0x023e4080u)

// Single speculative ROM read. The page has a fixed uncached address
// even while the menu and game are switching ARM9 programs. No SD
// address or destination supplied here can target a save journal.
enum { MusicIdle,MusicReading,MusicReady,MusicFailed };
typedef struct {unsigned state,offset,bytes,ticks;} MusicRequest;
#define MUSIC_REQUEST ((volatile MusicRequest*)0x023e4320u)
enum { PageStart=0x023e5000+6*15360,PageBytes=4*512 };
#define MUSIC_PAGE ((unsigned char*)PageStart)

// One speculative read into a fixed DSi-only page. The mailbox has no
// destination pointer or write command. A new room can ignore stale
// results without waiting, even if the transfer is still in progress.
enum { TurnIdle,TurnReading,TurnReady,TurnFailed };
typedef struct {unsigned state,offset,bytes;} TurnRequest;
#define TURN_REQUEST ((volatile TurnRequest*)0x023e4340u)
enum { TurnAddress=0x0240a000,TurnBytes=8192 };
#define TURN_PAGE ((unsigned char*)TurnAddress)
static inline int turn_span(unsigned pos,unsigned n){
    return n&&n<=TurnBytes&&!((pos|n)&511);
}
#ifdef __cplusplus
static_assert(::PageStart+::PageBytes==0x023fc000);
static_assert(0x023e4320+sizeof(MusicRequest)<=0x023e4340);
static_assert(0x023e4340+sizeof(TurnRequest)<=0x023e4400);
namespace twl {
template<class Copy>
inline bool requestTurn(volatile TurnRequest& page,unsigned pos,unsigned n,Copy copy){
    if(!turn_span(pos,n)||page.state==TurnReading)return false;
    bool same=page.offset==pos&&page.bytes==n;
    if(page.state==TurnReady&&same){
        __asm__ volatile("":::"memory");
        copy();
        __asm__ volatile("":::"memory");
        page.state=TurnIdle;
        return true;
    }
    if(page.state==TurnFailed&&same){
        page.state=TurnIdle;
        return false;
    }
    page.offset=pos;page.bytes=n;
    __asm__ volatile("":::"memory");
    page.state=TurnReading;
    return false;
}
}
#endif
