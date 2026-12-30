#pragma once
namespace village {
// The third grass, wood and stone hits live in the campaign bank, not
// next to their first two samples. Advance once for each real contact.
inline Fx surfaceCue(unsigned surface,unsigned& contacts){
    static constexpr Fx samples[][3]={
        {Fx::Grass1,Fx::Grass2,Fx::Grass3},
        {Fx::Stone1,Fx::Stone2,Fx::Stone3},
        {Fx::Wood1,Fx::Wood2,Fx::Wood3}
    };
    surface&=63; // Drop the DS buried flag and the damage bit.
    unsigned n=contacts++;
    if(surface==1)return Fx(unsigned(Fx::Metal1)+n%6);
    return samples[surface==0?0:surface==3?2:1][n%3];
}
}
