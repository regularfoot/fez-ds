#pragma once
namespace opening {
// Independently addressable shots. The index borrows the sprite scratchpad.
// The static tail of SwitchOff is held at black through the end of the shot.
struct Film {
    static constexpr unsigned Abstract=16, Shots=Abstract+4, Capacity=7800;
    static constexpr unsigned Stride=2;
    unsigned first[Shots+1],offset[Capacity+1];
};
constexpr unsigned FilmBytes=(sizeof(Film)+511)&~511u;
}
