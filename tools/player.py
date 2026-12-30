"""Use the same DS collision rules in the launcher, campaign and host replay."""
from pathlib import Path
import sys

source, grid, output = map(Path, sys.argv[1:])
text = source.read_text()


def once(pattern, replacement):
    global text
    if text.count(pattern) != 1:
        raise ValueError(f'Unexpected room.cpp at {pattern}')
    text = text.replace(pattern, replacement)


once('#include "room.hpp"', '#include "room.hpp"\n#include "footing_ds.hpp"')
once('    // Facades are built', '''#ifndef __arm__
''' + grid.read_text() + '''
    static_assert(sizeof jointOffsets/sizeof *jointOffsets == LocationCount+1);
    if (!footing::prepare(*this, jointOffsets, joints)) return false;
#endif
    // Facades are built''')

# The side and the underside of a blocking wall still use solid(). Filter
# only the three floor paths and the contact used by turns, grabs and loads.
start = text.index('const Platform* Supports::floorAt(')
end = text.index('bool Supports::exposed(', start)
floor = text[start:end]
if floor.count('p.solid()') != 2 or floor.count('return face;') != 2:
    raise ValueError('Unexpected floorAt implementation')
# A wall in front can hide a real floor at the player's depth. Keep
# the donor's same-layer search (PURPLE_LODGE_RUIN after rotating).
# Never fall back to standing on the closed front face itself.
text = (text[:start] + floor.replace('p.solid()', 'footing::top(p)')
        .replace('return face;', 'return footing::top(*face) ? face : nullptr;') + text[end:])
# Rear-only toes are below the silhouette of the cap in a straight
# projection. A hand reaching up through that ray must catch the crown.
once('if (!p.active() || x>=p.hi || y>=p.y || y<p.bottom()) continue;',
     'if (!p.active() || x>=p.hi || y>=p.y || y<p.bottom()) continue;\n'
     '        if (p.kind==1 && (p.surface&footing::Buried) && y>=p.y-.5f) continue;')
once('!footing::top(p) || fabsf(p.depth-depth)>p.halfDepth() ||\n                y<p.bottom()',
     '!footing::actual(p) || fabsf(p.depth-depth)>p.halfDepth() ||\n                y<p.bottom()')
# A quarter turn can put a real half-width toe directly in front of a
# higher riser. Keep that exact previous top, never the riser's image.
once('    // Keep an actual floor under the same foot', '''
    if (!rear && face->kind==1 && face->y>previousY && face->y<previousY+1 &&
        y<previousY && y>=previousY-.03125f) {
        for (const auto& p:window(x,x,y,previousY)) {
            if (x<p.hi && p.y==previousY && footing::rim(p,depth,face)) return &p;
        }
    }
    // Keep an actual floor under the same foot''')
once('return tile.active() && ((rear && fabsf(tile.depth-depth)<=tile.halfDepth()) || exposed(tile,x));',
     'return (rear && footing::actual(tile) && fabsf(tile.depth-depth)<=tile.halfDepth()) || (footing::top(tile) && exposed(tile,x)) ||'
     '\n           (!rear && (tile.surface&footing::Buried) && footing::rim(tile,depth,nearest(x,tile.y-.001f)));')
once('surface=support->surface&127;', 'surface=support->surface&63;')
# Keep a floating force-hugging surface in the depth buffer only.
once('            auto check=[&](const Platform*& nearest,float y) {',
     '            if (p.thin() && p.y>feet && p.bottom()<feet+Player::Height && !footing::mounted(*this,p,u,feet,depth)) continue;\n'
     '            auto check=[&](const Platform*& nearest,float y) {')
once('    if (background) {\n        if (!hit.any) {','''    if (background) {
        if (grounded && previous && !motion && !carrying &&
            r.across(*previous)!=-x && footing::stepForward(r,*this)) return;
        if (!hit.any) {''')
once('        auto support=plane.floorAt(x,pos.y-.001f,near,pos.y);',
     '''        auto support=plane.floorAt(x,pos.y-.001f,near,pos.y);
        // On leaving a thin prop, a new obstruction at the leading foot
        // can expose a nearer board. Keep ordinary wall pushes unchanged.
        if (!background && !motion && !carrying && previous && r.across(*previous)!=x) {
            float u=x+(left ? -1.f : 1.f)*(Radius-.001f);
            auto t=plane.nearest(u,pos.y-.001f);
            auto old=plane.nearest(2*x-u,pos.y+.001f);
            if (old && old->thin() && (old->flags&2) && old->front()<depth && depth<old->front()+.51f &&
                t && t->y==pos.y && t->depth>near+t->halfDepth() && footing::top(*t) &&
                !t->motion && !t->shape() && !t->harmful() && !t->thin() && !t->maskOnly() &&
                !r.sealed(r.side,u,pos.y+.001f,t->depth)) support=t;
        }''')
output.write_text(text)
