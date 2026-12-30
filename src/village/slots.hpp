#pragma once
namespace village {
// The launch menu and the game overlay are separate programs. Keep the
// selected profile next to the existing handoff data, outside cached RAM.
inline volatile unsigned& profile(){return *reinterpret_cast<volatile unsigned*>(0x023e4160);}
inline volatile unsigned& volumeLevel(){return *reinterpret_cast<volatile unsigned*>(0x023e4164);}
inline volatile unsigned& showRate(){return *reinterpret_cast<volatile unsigned*>(0x023e4168);}
inline volatile unsigned& largeHints(){return *reinterpret_cast<volatile unsigned*>(0x023e4170);}
inline volatile unsigned& worldZoom(){return *reinterpret_cast<volatile unsigned*>(0x023e4174);}
// Shared by the two ARM9 programs. This is the last accepted language,
// independent of the selected save slot and its journal generation.
inline volatile unsigned& languageCode(){return *reinterpret_cast<volatile unsigned*>(0x023e4178);}
struct SlotLayout {
    // The cartridge has 8192 bytes. Keep all four legacy header offsets for
    // slot one. On DSi each profile has its own independent 8 KiB file.
    static unsigned offset(unsigned id,unsigned page){
        constexpr unsigned village[][2]={{1024,1280},{1120,1376},{4480,7552}};
        constexpr unsigned story[][2]={{1536,4608},{2560,5632},{3520,6592}};
        if(page<2)return village[id][page];
        return story[id][page>=14]+256*((page-2)%12);
    }
    static unsigned capacity(unsigned id,unsigned page){
        if(page<2)return 96;
        unsigned limit=id?960:1024;
        unsigned at=256*((page-2)%12);
        return at<limit?limit-at:0;
    }
};
}
