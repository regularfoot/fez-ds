#pragma once
#include "catalog.hpp"
namespace campaign {
// Keep the 512-byte cartridge sector compatible with prebuilt banks.
// Both views use the original stars. Retain the four old rip tables for
// the source check, without stamping animated fragments around the rim.
struct RiftPage {
    static constexpr unsigned Tag=0x31544652,Frame=0xfc00;
    static constexpr Pixel Blue=0xfc00,Red=0x801f;
    unsigned magic;
    Pixel palette[4];
    uint16_t stars,begin[5];
    uint16_t points[56],edge[156];
    static const RiftPage* get(const uint8_t* mem,unsigned bytes){
        if(bytes<512)return nullptr;
        auto p=reinterpret_cast<const RiftPage*>(mem+bytes-512);
        if(p->magic!=Tag||p->stars>56||p->begin[4]>156)return nullptr;
        return p;
    }
};
static_assert(sizeof(RiftPage)<=512);
}
