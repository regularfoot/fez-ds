#pragma once
#include "bag.hpp"
#include "roads.hpp"
#if defined(__arm__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#pragma GCC target ("thumb")
#endif
namespace village {
// BIG_TOWER grants map access when Dot finishes her tour. The compact
// launcher has no model for the other 126 rooms until the next exit.
#if defined(__arm__) && !defined(__clang__)
__attribute__((noinline,optimize("Os"),target("thumb")))
#endif
static void districtMap(Travel& g,Foley& sound,RegionMap& lower,Pixel* scratch){
    using roads::Chart;
    constexpr unsigned count=roads::LocalCount;
    MapNode nodes[count];
    Pixel* photos=scratch+49152;
    static_assert(Chart::space(count)<=16384);
    Chart chart{scratch,photos,nodes,count};
    if(!roads::load(cards::Roads,nodes,sizeof(MapNode)/2,count)||
       !chart.begin(true)||!cards::sheet(cards::Legend,lower.p)){g.mediaError=true;return;}
    chart.district(g);
    unsigned cursor=0;
    for(unsigned i=1;i<count;i++)if(nodes[i].level==g.room().info.location)cursor=i;
    Navigation nav{};
    nav.center=nodes[cursor].pos;
    nav.angle=nav.target=g.room().side;nav.tilt=.45f;
    unsigned last=controller();
    Stylus touch;
    sound.play(Fx::MapOpen);
    blank();copy(SUB,lower.p);
    bool first=true;
    for(;;){
        sound.music.stream(sound.music.current,40);
        chart.draw(nav,cursor);
        unsigned pg=(IO16(0x0400000e)&0x800)?0:1;
        copy(MAIN+65536*pg,scratch);blank();
        if(first)IO32(0x04000000)=0x10805;
        IO16(0x0400000e)=0x4084|(pg<<11);
        camera(Native,128);
        if(first){
            first=false;
            cards::top.bubble((largeHints()?cards::LargeScroll:cards::Scroll)+unsigned(Label::Map_Title),
                            128,34,0,false,false,true);
        }
        unsigned held=controller(),hit=held&~last;last=held;
        if(hit&(Restart|Zoom|Slow|TimeSkip))break;
        Input input{};
        touch.read(input,TouchControls::Map,INPUT_IPC->touch);
        nav.time+=Tick;
        if(hit&(TurnLeft|TurnRight)){
            nav.target+=hit&TurnRight?1:-1;sound.play(Fx::TileTurn);
        }
        nav.angle+=(nav.target-nav.angle)*.19f;
        if(fabsf(nav.target-nav.angle)<.0005f)nav.angle=nav.target;
        nav.tilt=fmaxf(-1.25f,fminf(1.25f,nav.tilt+input.dragY*(.032f/3)));
        nav.target+=input.dragX*(.021f/3);
        int delta=hit&JumpKey?1:hit&InteractKey?-1:0;
        if(delta&&unsigned(nav.level+delta)<5){
            nav.level+=delta;sound.play(delta>0?Fx::MapZoomIn:Fx::MapZoomOut);
        }
        nav.zoom+=(nav.radius()-nav.zoom)*.2f;
        float a=nav.angle*1.570796327f,co=cosf(a),si=sinf(a);
        float speed=.015f*nav.zoom;
        int move=!!(held&Right)-!!(held&Left),climb=!!(held&Up)-!!(held&Down);
        nav.center.x+=move*co*speed;nav.center.z-=move*si*speed;nav.center.y+=climb*speed;
        if(move||climb)continue;
        float closest=nav.zoom*.16f;
        unsigned nearest=count;
        for(unsigned j=0;j<count;j++)if(chart.status[j]>=Chart::Visited){
            auto p=nodes[j].pos;
            float x=p.x-nav.center.x,y=p.y-nav.center.y,z=p.z-nav.center.z;
            float dx=x*co-z*si,dy=y*cosf(nav.tilt)-(x*si+z*co)*sinf(nav.tilt);
            float distance=sqrtf(dx*dx+dy*dy);
            if(distance<closest){closest=distance;nearest=j;}
        }
        if(nearest<count){
            if(cursor!=nearest)sound.play(Fx::CursorUp);
            cursor=nearest;nav.center=mix(nav.center,nodes[cursor].pos,.09f);
        }
    }
    cards::top.hide();sound.play(Fx::MapClose);
}
// While the cube is open the field rasterizer and the perspective list
// are both idle. Redraw the actual room when control returns to Gomez.
static void items(Travel& g,Foley& sound,RegionMap& lower,Pixel* scratch){
    uint8_t order[1]={};
    unsigned bits=g.receivedBits(),gold=g.awardedGold();
    bag::State state{{gold,unsigned(g.hasMap),0,unsigned(__builtin_popcount(g.anti))},
        0,0,g.keysHeld(),bits,0,order,order};
    bag::Cube cube{scratch,scratch+49152,scratch+49152+16384};
    int target=0;
    unsigned last=controller(),spots[4]={},age=0;
    bool dirty=true,flip=false;
    sound.play(Fx::MapOpen);
    for(;;){
        sound.music.stream(sound.music.current,40);
        if(dirty){
            state.spot=spots[state.face];
            cube.paint(state,[&](unsigned id,Pixel* dst){
                auto paper=g.pack.get<Pixel>(g.pack.pagesOfMap);
                memcpy(dst,paper+(id&1)*4096,8192);
            });
            cards::counters(lower,bits-gold*8,gold,__builtin_popcount(g.anti),g.keysHeld(),
                state.inspect?int(state.side^1):state.face==1&&state.spot<state.count[1]?0:-1);
            unsigned pg=(IO16(0x0400000e)&0x800)?0:1;
            copy(MAIN+65536*pg,scratch);blank();
            IO32(0x04000000)=0x10805;
            IO16(0x0400000e)=0x4084|(pg<<11);
            camera(Native,128);
            copy(SUB,lower.p);dirty=false;
            Navigation tab{};tab.face=state.face;tab.title(state.count[3]);
            if(state.inspect||tab.caption.shown==Label::None)cards::top.hide();
            else cards::top.bubble((largeHints()?cards::LargeScroll:cards::Scroll)+unsigned(tab.caption.shown),
                             128,34,0,false,false,true);
        }else blank();
        unsigned held=controller(),hit=held&~last;last=held;
        if(hit&(Restart|2048))break;
        if(hit&Slow){
            if(!state.inspect)break;
            state.inspect=false;dirty=true;flip=false;state.flip=state.side=0;
            sound.play(Fx::Cancel);continue;
        }
        int turn=(!!(hit&256))-(!!(hit&512));
        if(state.inspect){
            if(!flip&&(turn||(hit&(JumpKey|1024)))){
                state.side^=1;age=0;flip=true;sound.play(Fx::TileTurn);
            }
            if(flip){
                ++age;flip=age<12;
                state.flip=state.side?age/12.f:1.f-age/12.f;dirty=true;
            }
        }else if(turn){
            target+=turn;state.face=unsigned(target)&3;
            sound.play(Fx::TileTurn);
        }else if(state.face==1||state.face==2){
            unsigned w=state.face==1?3:2;
            auto& at=spots[state.face];
            if((hit&Right)&&at%w!=w-1)++at;
            else if((hit&Left)&&at%w)--at;
            else if((hit&Up)&&at>=w)at-=w;
            else if((hit&Down)&&at+w<w*w)at+=w;
            if(hit&(Up|Down|Left|Right)){dirty=true;sound.play(Fx::CursorUp);}
            if(hit&(JumpKey|1024)){
                if(at<state.count[state.face]){
                    state.inspect=true;dirty=true;sound.play(Fx::MapZoomIn);
                }else sound.play(Fx::Denied);
            }
        }
        if(state.angle!=float(target)){
            state.angle+=(target-state.angle)*.28f;
            if(fabsf(target-state.angle)<.015f)state.angle=target;
            dirty=true;
        }
    }
    cards::top.hide();sound.play(Fx::MapClose);
    g.last=last;
}
}
#if defined(__arm__) && !defined(__clang__)
#pragma GCC pop_options
#endif
