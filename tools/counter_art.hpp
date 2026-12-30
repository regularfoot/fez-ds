#pragma once
#include <cassert>

// In the 64 x 64 originals the cube corners lie at 31 + 8*k.
// Use six DS pixels per eight original pixels on the lower LCD and
// two in the save picker. The same rounding in both axes preserves
// the one-pixel highlight along every 45-degree edge.
namespace counterArt {
constexpr int coordinate(int delta,int step){
    return 31+(8*delta+(delta<0?-step/2:step/2))/step;
}
template<class Picture>
unsigned sample(const Picture& source,int x,int y,int middle,int step){
    assert(source.w==64&&source.h==64);
    int sx=coordinate(x-middle,step),sy=coordinate(y-middle,step);
    if(unsigned(sx)>=64||unsigned(sy)>=64)return 0;
    return source.color(sx,sy);
}
constexpr bool consistent(int step){
    for(int i=-3*step;i<=3*step;i++){
        int a=coordinate(i,step);
        if(a+coordinate(-i,step)!=62||coordinate(i+step,step)!=a+8)return false;
    }
    return true;
}
static_assert(consistent(6)&&consistent(2));
}
