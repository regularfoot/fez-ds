"""Generate DS-only include paths for the original portable simulation."""
import sys
from pathlib import Path
from textwrap import indent
src,out,player=map(Path,sys.argv[1:])
# Active room access is the one common loading point for doors, pipes,
# scripted jumps, warp gates, restarts and checkpoints.
text=(src/'room.hpp').read_text()
split='unsigned rotatingStart[4]' in text
if split:
    text='#define FEZ_DS_SPLIT 1\n'+text
assert text.count('return levels[location];')==2
text=text.replace('struct Game {','Room& ensureActive(Room&);\nstruct Game {')
text=text.replace('return levels[location];','return ensureActive(const_cast<Room&>(levels[location]));')
# The final DS magnification is applied by the LCD after rendering.
# Keep the selected scale next to the transient look state, outside saves.
look='bool looking=false, lookReturning=false;'
assert text.count(look)==1
text=text.replace(look,'bool looking=false, lookReturning=false, dsMagnified=false; unsigned char dsShade=0; float dsTurnShift=0;')
# Keep the occasional pipe transition in Thumb like the door transitions.
pipe='    bool pipeStep(Input in,float dt);'
assert text.count(pipe)==1
text=text.replace(pipe,'#if defined(__arm__) && !defined(__clang__)\n'
                  '    __attribute__((target("thumb"),optimize("Os")))\n#endif\n'+pipe)
# Each duration is derived only from the loaded frame and clip tables.
# Keep the same lifetime on the DS. Independent reference rooms loaded
# through the desktop reader still allocate their own storage.
assert text.count('float duration[128]{};')==1
text=text.replace('float duration[128]{};', 'Table<float,128> duration;')
text+='#define FEZ_DS_CLIP_TABLE 1\n'
parts=Path(__file__).resolve().parents[1]/'src/campaign'
# Use the same height filter in ARM builds and in the host replays.
# The shared 3DS source tree remains untouched.
assert text.count('#include "contact_bands.inc"')==1
text=text.replace('#include "contact_bands.inc"',(parts/'rows.inc').read_text()+
                  '\nvoid invalidateLiftContacts();\n#define FEZ_DS_LIFTS 1\n')
# Reuse the donor's swatches without linking the 3DS renderer or its GPU types.
mask=(src/'light_mask.hpp').read_text()
begin=mask.index('enum class PlayerPalette')
end=mask.index('} // namespace fez::light',begin)
text+='\nnamespace fez::light {\n'+mask[begin:end]+'}\n'
# Keep the donor's camera and tide equations. Leave the file loaders
# and GPU mesh in the desktop conversion step.
if 'struct Faraway {' in text:
    vistas=(src/'vistas.hpp').read_text()
    begin=vistas.index('struct Face {')
    end=vistas.index('struct Page {',begin)
    text+='\n#define FEZ_DS_ISLANDS 1\nnamespace fez::distant {\n'+vistas[begin:end]+'}\n'
# Already projected contacts are certified by the exporter. Keep a
# one-use flag next to keepFez in Room padding, outside save data.
assert text.count('bool keepFez=false;')==1
text=text.replace('bool keepFez=false;', 'bool keepFez=false,initialProjection=false,sealingBodies=true;\n    uint8_t sortedSides=0;')
text+='#define FEZ_DS_SORTED_SIDES 1\n'
text+='\n#define FEZ_DS_PROJECTED 1\n#define FEZ_DS_SEALED 1\n'
text+="""
#define FEZ_DS_ORDER 1
#define FEZ_DS_CLOUDS 1
namespace fez {
// Only the last simulation tick before a visible frame projects the
// clouds. Accumulate elapsed time, preserving the original wind speed.
inline bool deferClouds=false;
inline unsigned cloudScene=~0u;
inline float cloudTime=0;
constexpr unsigned OrderWords=256*192;
inline uint16_t* projectionOrder=nullptr;
// Keep the last single-body selection only while this projection is
// unchanged. Joining a second movement reverts to the ordered index.
struct BodySlice {
    static constexpr unsigned Capacity=48;
    uint32_t item[Capacity];
    unsigned id=0,count=0;
};
inline BodySlice recent[4];
}
"""
# The existing padding after floating can flag a purely vertical shift.
# A second change in the same tick falls back to the full transform.
text=text.replace('bool grounded=false,floating=false;', 'bool grounded=false,floating=false,verticalOnly=false;')
text=text.replace('disabled=!on; dirty=true;', 'disabled=!on; dirty=true; verticalOnly=false;')
p='        displacement=v;\n        dirty=true;'
assert text.count(p)==1 and 'verticalOnly=false' in text
text=text.replace(p,'        verticalOnly=!dirty && v.x==displacement.x && v.z==displacement.z;\n'+p)
anchor='    Supports collision(bool background) const {'
assert text.count(anchor)==1
text=text.replace(anchor,'    const Platform* safeFloor(unsigned view,Vec3 pos,bool back) const;\n'+anchor)
(out/'room.hpp').write_text(text)
(out/'packed.hpp').write_text((src/'packed.hpp').read_text())
(out/'dot.hpp').write_text((src/'dot.hpp').read_text())
items=(src/'collectible.hpp').read_bytes()
if b'shardCoordinate(' in items:
    items=b'#define FEZ_DS_SHARD 1\n'+items
(out/'collectible.hpp').write_bytes(items)
code=player.read_text()
timing='    for (unsigned i=0; i<info.clips; ++i) {'
assert code.count(timing)==1
code=code.replace(timing,'    if (!duration.allocate(info.clips)) return false;\n'+timing)
a=code.index('void ContactBands::select(')
b=code.index('Supports Supports::contacts(',a)
code=code[:a]+(parts/'windows.inc').read_text()+'\n'+code[b:]
assert code.count('range.data[i].lo<first')==1 and code.count('range.data[i].lo<=hi')==1
code=code.replace('range.data[i].lo<first','columnKey(range.data[i].lo)<columnKey(first)')
code=code.replace('range.data[i].lo<=hi','columnKey(range.data[i].lo)<=columnKey(hi)')
# Cache nearby static face intervals, but keep the precise full
# lookup for other views, moving mechanisms and overflowing columns.
ray='const Platform* Supports::nearest(float x,float y) const {'
assert code.count(ray)==1
code=code.replace(ray,ray+"""
    if(bands && data==bands->base && size==bands->count && bands->local.valid){
        const auto& m=bands->local;
        if(columnKey(x)>=m.first && columnKey(x)<=m.last &&
           columnKey(y)>=m.bottom && columnKey(y)<=m.top)
            return bands->ray(x,y,maxWidth);
    }""")
# The movable index is rebuilt whenever a rotating or translated body
# crosses a neighbour. Its lift subset must follow the same lifetime.
index='void Room::indexMovable(unsigned view) {'
assert code.count(index)==1
code=code.replace(index,(parts/'lifts.inc').read_text()+'\n'+index+'\n    invalidateLiftContacts();')
loop='''    for (unsigned i=0;i<movingRange[4];++i) {
        auto& p=platforms[movable[i]];
        if (p.motion) p.y=p.base+offsets[p.motion];
    }'''
if split:
    loop='''    for (unsigned view=0;view<4;++view)
        for (unsigned i=movingRange[view];i<rotatingStart[view];++i) {
            auto& p=platforms[movable[i]];
            if (p.motion) p.y=p.base+offsets[p.motion];
        }'''
assert code.count(loop)==1
code=code.replace(loop,'    liftContacts.update(*this);')
assert code.count('supports(d.side).contacts(x,x)')==1
code=code.replace('supports(d.side).contacts(x,x)','supports(d.side).window(x,x,y,y)')
# Exposing a face is a pure ray query. A horizontal sweep can
# only change the result when one of the two edges was crossed.
before=code.index('float Player::sweep(')
after=code.index('void Player::detach(',before)
sweep=code[before:after]
assert '|| !plane.exposed(p,next)' in sweep
sweep=sweep.replace('    float radius=', '    if(along==next)return next;\n    float radius=')
sweep=sweep.replace("""        if (!p.active() || p.kind || p.y<=pos.y || p.bottom()>=pos.y+height || !plane.exposed(p,next)) continue;
        if (along<=p.lo-radius && next>p.lo-radius) { next=p.lo-radius; speed=0; }
        if (along>=p.hi+radius && next<p.hi+radius) { next=p.hi+radius; speed=0; }""", """        if(!p.active() || p.kind)continue;
        float edge;
        if(next>along){
            edge=p.lo-radius;
            if(along>edge || next<=edge)continue;
        }else{
            edge=p.hi+radius;
            if(along<edge || next>=edge)continue;
        }
        if(p.y<=pos.y || p.bottom()>=pos.y+height || !plane.exposed(p,next))continue;
        next=edge;speed=0;""")
assert 'float edge;' in sweep
code=code[:before]+sweep+code[after:]
mark='bool Room::sealed(unsigned view,float x,float y,float depth) const {'
assert code.count(mark)==1
code=code.replace(mark,mark+'\n    if(!sealingBodies)return false;')
# The rider can also walk into a new column after the rail itself
# moves. Resolve occlusion there without pushing feet off a real deck.
# Keep the overlay within 512 KiB. These run on entry or view change.
for cold in ('void Player::reset(', 'Vec3 Room::doorway(', 'void Player::rotateGrip('):
    assert code.count(cold)==1
    code=code.replace(cold,'#if defined(__arm__) && !defined(__clang__)\n'
                      '__attribute__((target("thumb"),optimize("Os")))\n#endif\n'+cold)
wall='        hugWalls(room,walking && grounded ? &previous : nullptr);'
assert code.count(wall)==1
code=code.replace(wall,"""        if (support && support->shape() &&
            room.bodies[room.shapes[support->shape()-1].body].actor==Rail)
            determineBackground(room);
        else hugWalls(room,walking && grounded ? &previous : nullptr);""")
(out/'room.cpp').write_text(code)
for name in 'game story adventure warp elders'.split():
    text=(src/(name+'.cpp')).read_text()
    if name=='adventure':
        # Reuse the initial projection only on the first update after a
        # real load. Re-entering a door, hazards, or rotating a puzzle
        # in the same room must still rebuild all changed geometry.
        code=(src/'mechanisms.inc').read_text()
        # railStep has translated both rider and deck. Select the actual
        # collision side before testing the feet, just as on a view turn.
        unlock='if (locked && !a.locked()) player.determineBackground(r);'
        assert code.count(unlock)==1
        code=code.replace(unlock,"""if ((locked && !a.locked()) ||
        (support>=0 && player.grounded && r.bodies[support].actor==Rail))
        player.determineBackground(r);""")

        # A chain of explosions tests up to 25 columns per blast. Skip
        # contacts on other storeys before evaluating the donor's full
        # predicate. Each fuse still sees previous columns in u,v order.
        hazards=(src/'hazards.inc').read_text()
        hit='r.supports().contacts(col,col)'
        assert hazards.count(hit)==1 and text.count('#include "hazards.inc"')==1
        hazards=hazards.replace(hit,'r.supports().window(col,col,y,y)')
        # Large bomb walls have many dormant poses. All timers are
        # finite; contactKey preserves signed zero. Crumblers and watchers
        # still run their own checks with no active timer.
        idle='        if (m.blast>=0 &&'
        injury='        player.tick(r,{},dt);'
        assert hazards.count(idle)==1 and hazards.count(injury)==1
        hazards=hazards.replace(idle,"""        if (b.actor!=Crumbler && b.actor!=Watcher &&
            (contactKey(m.blast)&contactKey(m.rebuild)&contactKey(m.glitch)&contactKey(m.fuse))<0) continue;
"""+idle)
        hazards=hazards.replace(injury,"""        bands.focus(r.collision(player.background),
                    player.background?-r.across(player.pos):r.across(player.pos),player.pos.y);
"""+injury)
        text=text.replace('#include "hazards.inc"',hazards)
        # A solved tuning fork or QR panel also removes its stationary
        # contacts. These are not in syncBodies' moving-shape list. Drop
        # the focused ray cache on both removal and slot restoration:
        # another cell may have been fully covered by the old one.
        toggle='    m.enable(!hidden);'
        if 'static void syncReplacement(' in code:
            assert code.count(toggle)==1
            code=code.replace(toggle,toggle+"""
    g.bands.local.valid=g.bands.local.overflow=false;
    r.sortedSides=0;""")
        # A distant door cannot light up. Perform the cheap player
        # test before checking the projection of the two door rows.
        assert text.count('enabled(p.door) && nearPassage(p.door)')==1
        text=text.replace('enabled(p.door) && nearPassage(p.door)',
                          'nearPassage(p.door) && enabled(p.door)')
        assert code.count('r.supports().contacts(x-radius,x+radius)')==1
        code=code.replace('r.supports().contacts(x-radius,x+radius)',
                          'r.supports().window(x-radius,x+radius,point.y-.016f,point.y+.016f)')
        # The DS has no fast floating-point comparator. Use an adaptive
        # merge on borrowed screen memory. Keep the donor sort as fallback.
        sort='void sortContacts(Platform* list,unsigned count) {'
        assert code.count(sort)==1
        helper=(Path(__file__).resolve().parents[1]/'src/campaign/order.inc').read_text()
        # Share the same finite float comparison on the small insertion
        # sort, qsort fallback, neighbour probes and projection merge.
        decl='int byLeftEdge(const void* a,const void* b) {'
        key,helper=helper.split('// Projection comparison',1)
        assert code.count(decl)==1
        code=code.replace(decl,key+decl)
        for f in ('lo','hi','base','depth'):
            test=f'    if (x.{f}!=y.{f}) return x.{f}<y.{f} ? -1 : 1;'
            assert code.count(test)==1
            code=code.replace(test,f'    if (contactKey(x.{f})!=contactKey(y.{f})) return contactKey(x.{f})<contactKey(y.{f}) ? -1 : 1;')
        code=code.replace(sort,helper+'\n'+sort+'\n    if (orderContacts(list,count)) return;')
        if 'void mergeTurn(' in code:
            begin=code.index('void mergeTurn(')
            end=code.index('\n}',begin)
            merge=code[begin:end]
            assert 'static Platform turns[capacity];' in merge
            merge=merge.replace('static Platform turns[capacity];',"""
    // The inactive depth buffer also stores the three index arrays
    // used by orderContacts. Reserve a disjoint suffix for the turn.
    constexpr unsigned words=capacity*sizeof(Platform)/sizeof(uint16_t);
    static_assert(words<OrderWords && sizeof(Platform)%sizeof(uint16_t)==0);
    if (!projectionOrder || count>(OrderWords-words-1)/3) {
        sortContacts(list,count);
        return;
    }
    auto* turns=reinterpret_cast<Platform*>(projectionOrder+OrderWords-words);""".lstrip())
            merge=merge.replace('byLeftEdge(list+kept-1,&p)>0',
                                'beforeContact(p,list[kept-1])')
            merge=merge.replace('byLeftEdge(list+kept-1,turns+n-1)>0',
                                'beforeContact(turns[n-1],list[kept-1])')
            merge=merge.replace('qsort(turns,n,sizeof(Platform),byLeftEdge);',
                                'sortContacts(turns,n);')
            assert 'byLeftEdge(' not in merge and 'qsort(' not in merge
            code=code[:begin]+merge+code[end:]
        start=code.index('void Game::syncBodies() {')
        stop=code.index('    if (r.initialClimbs.data)',start)
        sync=code[start:stop]
        assert sync.count('    if (!changed) return;')==1
        assert sync.count('if (!m.dirty) continue;')==1
        sync=sync.replace('    if (!changed) return;',"""    const bool fresh=r.initialProjection && !bands.base;
    r.initialProjection=false;
    if (!changed) return;
    bool prepared[256];
    if (fresh) {
        for (unsigned i=0;i<r.bodyCount;++i) {
            const auto& m=machines.poses[i];
            prepared[i]=r.bodies[i].actor!=Watcher && !m.disabled && !m.quarter &&
                !m.displacement.x && !m.displacement.y && !m.displacement.z;
        }
    }""")
        sync=sync.replace('if (!m.dirty) continue;',
                          'if (!m.dirty || (fresh && prepared[s.body])) continue;')
        # The older importer has a single movable range. Leave that
        # loop intact on old data, including its whole-projection sort.
        if split:
            assert 'r.rotatingStart[view]' in sync and 'rotated' in sync
            # Keep the authored transform and its exact equality tests.
            # The DS only narrows the list that needs transforming.
            def patch(before,after):
                global sync
                assert sync.count(before)==1, before
                sync=sync.replace(before,after)
            patch("    bool changed=false,", "    unsigned bodies=0,one=0;\n    bool changed=false,")
            patch("        changed=true;","        changed=true; one=i+1; ++bodies;")
            loop="    for (unsigned view=0;view<4;++view) {"
            patch(loop,"""    DeckHeight deck;
    // A changed shape is projected from the same world pose into up
    // to four sides. Share only this step's world transform, including
    // the original floating-point pivot math. If two shapes share a slot,
    // recompute the displaced shape on its next access.
    struct PoseSample {
        unsigned shape,face;
        Vec3 center;
        float width[2],base;
        uint16_t thickness[2];
        uint8_t height;
    } samples[32];
    unsigned occupied=0;
"""+loop)
            patch("        for (unsigned k=r.movingRange[view];k<end;++k) {","""        auto& slice=recent[view];
        const unsigned id=bodies==1 && !fresh ? one : 0;
        bool reuse=id && slice.id==id;
        auto* all=r.movable.data+r.movingRange[view];
        auto* group=reuse ? slice.item : all;
        unsigned length=reuse ? slice.count : end-r.movingRange[view];
        unsigned updates=0;
        for (unsigned k=0;k<length;++k) {""")
            patch("            auto& p=r.platforms[r.movable[k]];","""            unsigned index=group[k];
            auto& p=r.platforms[index];""")
            patch("bands.expand(r.movable[k]-range.first,p);","bands.expand(index-range.first,p);")
            needle="            Vec3 v={s.center.x-b.pivot.x,"
            patch(needle,"""            if (updates<BodySlice::Capacity) slice.item[updates]=index;
            ++updates;
            if (m.verticalOnly && b.actor==Raft && !m.quarter && !fresh) {
                deck.update(s,b,m,r.offsets,p);
                if (bands.base==r.platforms.data+range.first)
                    bands.rows[index-range.first].top=deck.row;
                sort=true;
                continue;
            }
"""+needle)
            a=sync.index(needle)
            b=sync.index("            float x=(view&1)",a)
            c=sync.index("            if (view&2)",b)
            transform=indent(sync[a:b].rstrip(),"    ")
            patch(sync[a:c],"""            unsigned key=p.shape()&31;
            PoseSample& cell=samples[key];
            if(!(occupied&(1u<<key))||cell.shape!=p.shape()){
                occupied|=1u<<key;
                cell.shape=p.shape();
"""+transform+"""
                cell.center=center;
                cell.width[0]=fabsf(dims.x);
                cell.width[1]=fabsf(dims.z);
                float h=fabsf(dims.y);
                cell.base=center.y+h*.5f;
                cell.height=uint8_t(roundf(h*16));
                cell.thickness[0]=uint16_t(roundf(cell.width[1]*32));
                cell.thickness[1]=uint16_t(roundf(cell.width[0]*32));
                cell.face=axis==5 ? 4-q : axis==6 ? q : 0;
            }
            float x=(view&1) ? -cell.center.z : cell.center.x;
            float z=(view&1) ? cell.center.x : cell.center.z;
            float w=cell.width[view&1];
""")
            patch("p.base!=center.y+h*.5f","p.base!=cell.base")
            patch("p.base=center.y+h*.5f;","p.base=cell.base;")
            patch("p.height=uint8_t(roundf(h*16));","p.height=cell.height;")
            patch("p.thickness=uint16_t(roundf(d*32));","p.thickness=cell.thickness[view&1];")
            face="(view+(axis==5 ? 4-q : axis==6 ? q : 0))"
            assert sync.count(face)==2
            sync=sync.replace(face,"(view+cell.face)")
            patch("        if (sort) {","""        bool small=updates<=BodySlice::Capacity;
        slice.id=small ? id : 0;
        slice.count=updates;
        if (sort) {""")
            patch("""            for (unsigned k=r.movingRange[view];k<end && !crossed;++k) {
                unsigned j=r.movable[k];""","""            const auto* list=small ? slice.item : all;
            unsigned count=small ? updates : end-r.movingRange[view];
            for (unsigned k=0;k<count && !crossed;++k) {
                unsigned j=list[k];""")
            patch("            if (!crossed) continue;","""            if (!crossed) continue;
            // Imported ties can use a different order than byLeftEdge
            // (half steps on BIG_OWL). Establish the full order on the
            // first crossing before merging any moved subset in place.
            if ((r.sortedSides&(1u<<view)) && repairContacts(r,view,bands,slice.item,updates)) continue;
            r.sortedSides|=1u<<view;""")
        code=code[:stop]+code[stop:].replace("        m.dirty=false;","        m.dirty=m.verticalOnly=false;")
        assert text.count('#include "mechanisms.inc"')==1
        text=text.replace('#include "mechanisms.inc"',code[:start]+sync+code[stop:])
    if name=='game':
        # clearSceneState -> resetMechanisms -> parkRails reads entry.
        # Select the receiving door before it places the decks and contacts.
        arrival='                entry=portal=unsigned(room().entrance(dest.targetDoor));'
        clear='                clearSceneState();'
        assert text.count(arrival)==1 and text.count(clear)==1
        if text.index(arrival)>text.index(clear):
            text=text.replace(arrival+'\n','').replace(clear,arrival+'\n'+clear)
        # The LCD uses affine zoom, independent of the scripted camera.
        # Apply the same 40% look range to the visible 256 x 192 image.
        # At 2x leave two extra source pixels for the cap at full tilt.
        a=text.index('    const float limitX=.4f*400/pixels,limitY=.4f*240/pixels;')
        b=text.index('    target=constrained(target);',a)
        text=text[:a]+'''    const float limitY=.4f*240/pixels;
    const float panX=dsMagnified?3.2f:6.4f,panY=dsMagnified?2.25f:4.8f;
    if (act!=Act::Free || phase!=Playing || in.clampLook) looking=false;
    else if (!cinematic() && (in.lookX || in.lookY)) {
        if (!looking) stickyCenter=camera;
        looking=true;
        lookReturning=false;
        lookOrigin=player.pos;
        auto point=r.point(u+in.lookX*panX,player.pos.y+.5f+in.lookY*panY,r.depth(target));
        stickyCenter=mix(stickyCenter,point,.05f);
    } else if (looking) {
        if (fabsf(u-r.across(lookOrigin))>.001f || fabsf(player.pos.y-lookOrigin.y)>.001f)
            lookReturning=true;
        if (lookReturning) {
            // Ease back as soon as the player moves, even when the old
            // focus is several blocks away from the automatic camera.
            stickyCenter=mix(stickyCenter,r.point(u,v,r.depth(target)),fminf(1,dt*6.5f));
            if (player.grounded && fabsf(r.across(stickyCenter)-u)<.1f && fabsf(stickyCenter.y-v)<.1f)
                looking=false;
        }
    }
    if (looking) {
        // A running player can outpace look smoothing, especially at 2x.
        // Keep the entire sprite visible without jumping to the centre.
        auto bound=[](float x,float ref,float d){return fmaxf(ref-d,fminf(x,ref+d));};
        if (r.side&1) stickyCenter.z=bound(stickyCenter.z,player.pos.z,panX);
        else stickyCenter.x=bound(stickyCenter.x,player.pos.x,panX);
        stickyCenter.y=bound(stickyCenter.y,player.pos.y+.5f,panY);
        camera=constrained(stickyCenter);
        return;
    }
'''+text[b:]
        # Reuse the save loader's real-footing test for live checkpoints.
        # The first mark after reset is the scripted entry, which can be
        # airborne. Do not let a transient pose replace it.
        a=text.index('// A wall can push the player')
        b=text.index('    safe=player.pos;',a)
        text=text[:a]+"""void Game::markGround() {
    safeTime=0;
    if (checkpoint.ready && !room().safeFloor(room().side,player.pos,player.background)) return;
"""+text[b:].replace('    safeTime=0;\n    if (!checkpoint.ready)', '    if (!checkpoint.ready)',1)
        test='if (transientFloor(room(),player)) safeTime=0;\n                    else markGround();'
        assert text.count(test)==1
        text=text.replace(test,'markGround();')
        # A temporary obstacle or rising water can invalidate a previously
        # good mark. Fall back to the existing visit restart in that case.
        restart='    if (restart && checkpoint.ready) {'
        assert text.count(restart)==1
        text=text.replace(restart,"""    if (checkpoint.ready && (restart || (room().outside() &&
        !room().safeFloor(safeSide,safe,safeBackground)))) {""")
        start='        turnDir=direction ? direction : queuedTurn;'
        assert text.count(start)==1
        text=text.replace(start,start+'\n        dsTurnShift=act==Act::Free ? footing::turnShift(room(),player,turnDir,camera) : 0;')
        turn="    r.side=(int(r.side)+turnDir+4)%4;"
        assert text.count(turn)==1
        text='#include "footing_ds.hpp"\n'+text.replace(turn,
            '    if (act==Act::Free) footing::turnSupport(r,player,turnDir,player.pos);\n'+turn)
        for line,extra in (('    tickScene(player.clip==Die ? Input{} : input,dt);',
                            '    dsShade=footing::layerStep(location==before?dsShade:0,player);'),
                           ('    player.reset(room());','    dsShade=0;')):
            assert text.count(line)==1
            text=text.replace(line,line+'\n'+extra)
        # Room changes and turn completion run infrequently. Keep these
        # in Thumb to fit both overlays. Movement and drawing stay in ARM.
        for method in ('void Game::markGround(', 'bool Game::linked(', 'void Game::reset(', 'void Game::respawn(',
                       'void Game::beginDoor(', 'bool Game::useCrypt(', 'void Game::emergeCrypt(',
                       'void Game::newGame(', 'void Game::resume(', 'void Game::wrapHeight(',
                       'void Game::tickScene(', 'bool Game::sightStep(', 'void Game::updatePreview(',
                       'void Game::turn(', 'bool Game::tryTunnel(', 'void Game::crossTunnel('):
            assert text.count(method)==1
            text=text.replace(method,'#if defined(__arm__) && !defined(__clang__)\n'
                              '__attribute__((target("thumb"),optimize("Os")))\n#endif\n'+method)
        # The award belongs to New Game +. Reject stale FirstPerson
        # flags before B can be consumed by the first-person camera.
        gate='if (!(in.view || in.back) || !(history.global&WorldHistory::FirstPerson) ||'
        assert text.count(gate)==1
        text=text.replace(gate,'if (!(in.view || in.back) || !glasses() || !fez || !(history.global&WorldHistory::FirstPerson) ||')
        at=text.index('    if (air.clouds.masks)\n        air.clouds.tick(dt,')
        end=text.index('    if (!r.hasLayers())',at)
        text=text[:at]+'''    if(cloudScene!=location){cloudScene=location;cloudTime=0;}
    if(air.clouds.masks)cloudTime+=dt;
    if(air.clouds.masks&&(!deferClouds||turning()||sight.active||cloudTime>=.1f)){
'''+text[at:end].split('\n',1)[1].replace('air.clouds.tick(dt,','air.clouds.tick(cloudTime,')+'''        cloudTime=0;
    }
'''+text[end:]
        # Preserve the input condition of the doorway animation; with
        # no upward input its pure collision test has no consumer.
        text=text.replace('int at=player.carrying ? -1 : player.door(room());',
            'int at=player.carrying||lockDoor||input.jump||input.climb<=.5f ? -1 : player.door(room());')
        step="            player.tick(room(),input,dt);"
        assert text.count(step)==1
        text=text.replace(step,"""            bands.focus(room().collision(player.background),
                        player.background?-room().across(player.pos):room().across(player.pos),player.pos.y);
"""+step)
    if name=='story':
        # The DS has a separate tile bank for each view. Pin the entrance
        # flyover to its landing side. The pyramid capture, interactive
        # turns, chest and ritual have their own camera paths.
        start=text.index('void Game::spiral(')
        stop=text.index('void Game::dotPan(',start)
        scene=text[start:stop]
        a=scene.index('    float phi=base+')
        b=scene.index('    float rate=',a)
        scene=scene[:a]+"""    float w=room().info.width*.5f,h=room().info.depth*.5f;
    float x=w*sinf(base),z=h*cosf(base);
    d.angle=room().side;
"""+scene[b:]
        scene=scene.replace('    d.angle=facing(d.angle,angle,rate);\n','')
        scene=scene.replace('    if (actTime>=d.duration) d.angle=room().side;\n','')
        text=text[:start]+scene+text[stop:]
    (out/(name+'.cpp')).write_text(text)
# Keep the release frame synchronized with the current 3DS carry jump.
blocks=(src/'blocks.inc').read_text()
# In ZU_4_SIDE several blocks share the same horizontal footprint.
# A candidate that cannot replace the best support never needs a
# second visibility query. Keep the donor's stable depth tie-break.
exposure='        if (depth>p.halfDepth()+.49f && !r.supports().exposed(p,next)) continue;'
winner='        if (p.y>best || (p.y==best && depth<dist)) {'
assert blocks.count(exposure)==1 and blocks.count(winner)==1
blocks=blocks.replace(exposure+'\n'+winner,winner+'\n    '+exposure)
# Several almost coincident faces ask the same visibility question.
# The list cannot move during this sweep. Cache just that last ray.
query="    if (radius) for (const auto& p:r.supports(facing).window"
assert blocks.count(query)==1
blocks=blocks.replace(query,"""    float lastX=0,lastY=0;
    const Platform* cover=nullptr;
    bool ray=false;
    auto visible=[&](const Platform& p,float u) {
        float x=fminf(p.hi-.001f,fmaxf(p.lo+.001f,u));
        if(!ray || x!=lastX || lastY!=p.y) {
            cover=r.supports().nearest(x,p.y-.001f);
            lastX=x;lastY=p.y;ray=true;
        }
        return cover && cover->solid() && fabsf(cover->y-p.y)<.0001f && cover->motion==p.motion;
    };
"""+query)
blocks=blocks.replace('!r.supports().exposed(p,next)','!visible(p,next)')
start='void Game::resetBlocks() {'
assert blocks.count(start)==1
blocks=blocks.replace(start,(parts/'sockets.inc').read_text()+'\n'+start+'\n    sockets.exact=false;')
loop='''    for (unsigned j=0;j<r.bodyCount;++j) {
        const auto& b=r.bodies[j];
        if (b.actor==Raft || pickupBody(b.actor)) moveBlock(j,dt,support);
    }'''
assert blocks.count(loop)==1
blocks=blocks.replace(loop,'''    if(sockets.sweep(*this,r,support,dt)){
        for (unsigned j=0;j<r.bodyCount;++j) {
            const auto& b=r.bodies[j];
            if (b.actor==Raft || pickupBody(b.actor)) moveBlock(j,dt,support);
        }
        if(sockets.exact&&!sockets.same(r,a))sockets.exact=false;
    }''')
(out/'blocks.inc').write_text(blocks)
# Particle positions are purely visual. Keep births, expiry, weather RNG
# and lightning at their exact cadence. Reconstruct the visible particles
# from their spawn position, initial velocity and age in the renderer.
rain=(src/'rain.inc').read_text()
for motion in ['    p.pos.y-=50*dt;', '''    p.velocity.y-=.4f*dt/Tick;
        p.pos.x+=p.velocity.x*dt;
        p.pos.y+=p.velocity.y*dt;
        p.pos.z+=p.velocity.z*dt;''']:
    assert rain.count(motion)==1
    rain=rain.replace(motion,'    // DS projects the trajectory when drawing the visible streaks.')
# The ten consecutive births share a clock. Reuse an identical sum,
# including its IEEE rounding. Expiry and swap order are unchanged.
for token,span in [('w.count','.6f'),('w.splashes','.275f')]:
    start=rain.index('    for (unsigned i=0;i<'+token+';)')
    stop=rain.index('    }',start)
    step=rain[start:stop]
    assert step.count('p.age+=dt;')==1
    step=step.replace('p.age+=dt;',"""unsigned key;
        __builtin_memcpy(&key,&p.age,sizeof key);
        if(key!=previous){
            previous=key;
            age=p.age+dt;
            expired=age>="""+span+""";
        }
        p.age=age;""").replace('if (p.age>='+span+')','if (expired)')
    rain=rain[:start]+"""    {
    unsigned previous=~0u;
    float age=0;
    bool expired=false;
"""+step+'    }\n'+rain[stop:]
(out/'rain.inc').write_text(rain)

save=(src/'save.cpp').read_text()
# Both in-memory returns and old save slots require a static top. Keep
# the donor's rear, corner and wall contact tolerances in one place.
a=save.index('        float sign=back ?',save.index('void Save::restore('))
b=save.index('            pos.y=p.y;',a)
c=save.index('        if (!valid)',b)
check=save[a:b]
assert check.count('p.motion || !p.solid()')==1
check=check.replace('p.motion || !p.solid()', 'p.motion || p.shape() || p.harmful() || p.maskOnly() || !p.solid()')
save=save[:a]+"""        if (auto* floor=r.safeFloor(side,pos,back)) {
            pos.y=floor->y;
            g.player.surface=floor->surface;
            valid=true;
        }
"""+save[c:]
check=check.replace('r.across(pos)','r.across(view,pos)').replace('r.depth(pos)','r.depth(view,pos)')
check=check.replace('auto plane=r.collision(back);','auto plane=r.supports(back ? view^2 : view);\n        plane.rear=back;')
# A scripted arrival can begin off the floor. Keep the door and all
# progress in that case, without attaching a resumable position.
save=save.replace('if (location!=House && location!=House3D) flags|=HasPosition;',
    """if (location!=House && location!=House3D &&
        g.room().safeFloor(side,g.safe,g.safeBackground)) flags|=HasPosition;""")
helper="""const Platform* Room::safeFloor(unsigned view,Vec3 pos,bool back) const {
    const auto& r=*this;
    float y=pos.y;
"""+'\n'.join(line[4:] for line in check.splitlines())+"""
        return &p;
    }
    return nullptr;
}

"""
save=save.replace('void Save::capture(',helper+'void Save::capture(')

(out/'state.cpp').write_text('#include "room.hpp"\nnamespace fez {\n'+save[save.index('bool Save::valid('):save.index('void Store::load(')]+'\n}\n')
