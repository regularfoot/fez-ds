#pragma once
#include <stdint.h>
#include "zoom.hpp"
namespace cards {
// Sector-aligned indexes relative to the end of the opening archive.
enum Id : unsigned {
    Stars, Legend, Front, Back, Prompt, Cover, Arrow, MapArt, StartPrompt, Roads,
    Icons=10, Sides=21, Pieces=25, Photos=27, DistrictPhotos, MapSymbols, SaveNotice, Node=32, Local=180, Dialogue=200, Big=Dialogue+384, Scroll=Big+384,
    LargeScroll=Scroll+128, Mail=LargeScroll+128, LargeMail=Mail+3, Preview=Mail+8, DoorKey=Mail+159, Main=Mail+160,
    Pause=Main+18, Help=Pause+4, HelpPaused=Help+4, Management=HelpPaused+3,
    Confirm=Management+6, Slots=Confirm+5, Audio=Slots+6,
    Settings=Audio+242, Controls, SaveError=Controls+2, BadSlot, ItemLine,
    SaveWarning=1790, AreaWarning, Credits=1792, Count=2048
};
// Per size: paper, one sector of ink per character, completed letter.
// Retain the old menu offsets used in both overlays.
enum Item : unsigned {
    ZoomFirst=0, ZoomLast=village::LastZoom, SkipIntro, Reading,
    LanguageName=Reading+2, ItemCount
};
static_assert(LargeMail+3<=Main&&ItemLine+2*ItemCount<=SaveWarning&&Count%64==0);
// Exact 64x64 texel centres, reused on both axes for each map node.
struct NodeSample {
    static constexpr unsigned Max=96;
    uint8_t at[Max];
    explicit NodeSample(unsigned size){
        for(unsigned i=0;i<size;++i)at[i]=(2*i+1)*32/size;
    }
};
// Independent LZ4 blocks have exactly 2048 pixels except the last.
// A zero sector count means raw pixels. The letter ink sectors are
// always raw so the pen can read just one glyph at a time.
struct Image { uint32_t back; uint16_t w; uint8_t h,sectors; };
constexpr unsigned Directory=Count*sizeof(Image), Chunk=2048;
constexpr unsigned Languages=10, Limit=384, PreviewSize=42;
#ifdef FEZ_FULL
inline const uint16_t* postcard(unsigned number);
#endif
struct Language {
    uint32_t directory, script;
    uint16_t code, pages, letters, credits;
};
struct Catalog {
    static constexpr unsigned Magic=0x31434c46; // FLC1
    uint32_t magic,length,primary,mask;
    Language entries[Languages];
    uint8_t reserved[512-16-Languages*sizeof(Language)];
};
struct Cues {
    uint16_t event[Limit],delay[Limit];
};
static_assert(sizeof(Catalog)==512 && sizeof(Cues)==1536 && sizeof(Image)==8);
}
