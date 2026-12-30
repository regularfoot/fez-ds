#pragma once
#include "layout.hpp"
namespace village::startup {
// The only resident data in Stage on launch is the SD error font.
// Its glyphs follow this header until the title sequence reuses Stage.
struct Font {
    char magic[4]={'F','N','T','1'};
    unsigned glyphs;
};
static_assert(sizeof(Font)==8);
}
