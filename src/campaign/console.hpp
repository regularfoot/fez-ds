#pragma once
#include "panels.hpp"
#if defined(__arm__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#pragma GCC target ("thumb")
#endif
namespace campaign {
static void lowerScreen(Display& c,const Game& g,bool warning){
    auto& inv=g.inventory;
    unsigned cubes=g.awardedGold(),parts=g.receivedBits()-cubes*8;
    bool paper=(g.effect==Reward::Map&&g.rewardStep()>=1)||
               (g.overlay==Overlay::Inventory&&g.nav.face==1&&g.nav.selection[1]<inv.maps)||g.overlay==Overlay::Treasure;
    const bool blank=!g.fez||!g.dotDone||g.act==Act::Restart||g.ending.controls()||g.flow.screen==Screen::Credits;
    unsigned mode=blank?0:g.overlay==Overlay::Map?1:paper?2+(g.overlay==Overlay::Treasure?(g.mapSide^1):0):4;
    Display::Status next{unsigned(g.location),cubes,inv.anti,inv.keys,warning,int(mode),parts,g.revision};
    c.updated=!c.cached||memcmp(&next,&c.previous,sizeof next);
    if(!c.updated)return;
#if defined(FEZ_DSI) && !defined(FEZ_RETAIL)
    village::Interval redraw(village::elapsedFrame.lower);
#endif
    c.previous=next;c.cached=true;
    if(!mode)cards::clear(c.p);
    else if(mode==1)cards::sheet(cards::Legend,c.p);
    else{
        cards::counters(c,parts,cubes,inv.anti,inv.keys,mode<4?int(mode)-2:-1);
        if(mode==4&&(g.progress.hints&(1u<<WorldMap))){
            auto& tree=g.story;
            for(unsigned k=0;k<tree.nodeCount;++k){
                if(tree.nodes[k].level!=g.location||!g.nodeVisited(k))continue;
                unsigned n=0,list[160];
                for(unsigned j=0;j<tree.nodeCount;j++){
                    if(k!=j&&((j&&tree.nodes[j].parent==k)||(k&&tree.nodes[k].parent==j)))list[n++]=j;
                }
                cards::region(c.p,n,[&](unsigned j,int x,int y,int size){
                    unsigned id=j==n?k:list[j];
                    cards::node(c.p,id,x,y,size,g.nodeVisited(id),j==n,g.complete(id));
                });
                break;
            }
        }
    }
    if(warning&&!cards::stamp(c.p,cards::SaveWarning,0,0))c.text(128,8,u"SD !",65535,true);
}
#ifdef FEZ_FULL
// Hardware affine scaling and the speech anchor must use the same transform.
static int worldStep(const Game& g){
    unsigned level=village::worldZoom();
    return level<=village::LastZoom&&level&&g.overlay==Overlay::None&&!g.cinematic()&&
           !g.ending.controls()&&!g.scope.active()&&g.act==Act::Free?village::zoomStep(level):256;
}
static void upperScreen(const Game& g,const Viewer& view){
    auto& layer=cards::top;
    if(auto page=g.speech()){
        if(page->group==Letter){
            layer.letter(village::largeHints(),g.letter.visible());
            return;
        }
        unsigned id=(village::largeHints()?cards::Big:cards::Dialogue)+unsigned(page-g.story.pages);
        int height=15;
        auto at=g.hero();
        if(g.speaker>=0){
            auto pose=g.pose(g.speaker);at=pose.pos;height=g.room().frame(pose.clip,0).h;
        }else if(dotSpeech(page->group)){at=g.dot();height=12;}
        if(page->below())at=g.gem();
        int zoom=worldStep(g);
        int x=128+(view.sceneX(at)-128)*256/zoom,y=96+(view.sceneY(at)-96)*256/zoom;
        if(page->below())x+=view.scaleEdge(51,view.sceneScale);
        int head=y-(page->below()?-6:view.scaleEdge(height,view.sceneScale)*256/zoom+3);
        if(page->group==MapHelp){x=128;head=0;}
        layer.bubble(id,x,head,y,g.pageTime>g.promptAt,page->below(),page->group==MapHelp);
    }else{
        Label tip=g.tutorial.shown;
        if(g.overlay==Overlay::Inventory)tip=g.nav.caption.shown;
        else if(g.overlay==Overlay::Map)tip=Label::Map_Title;
        else if(g.overlay==Overlay::Treasure)tip=Label::None;
        if(tip!=Label::None)layer.bubble((village::largeHints()?cards::LargeScroll:cards::Scroll)+unsigned(tip),
            128,g.overlay==Overlay::None?50:34,0,false,false,true);
        else layer.hide();
    }
}
#endif
}
#if defined(__arm__) && !defined(__clang__)
#pragma GCC pop_options
#endif
