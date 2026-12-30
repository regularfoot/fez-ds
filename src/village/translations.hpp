#pragma once
#include "panels.hpp"
#include "captions.hpp"

#if defined(FEZ_FULL)||defined(FEZ_HOST_CARDS)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
namespace cards {
inline bool readCues(const Language& lang,Cues& data){
    if(!sector(end()-lang.script,&data,sizeof data)||data.event[0])return false;
    for(unsigned i=1;i<lang.pages;i++){
        unsigned d=unsigned(data.event[i])-unsigned(data.event[i-1]);
        if(d>1)return false;
    }
    return true;
}
// Resolve a page through its script event. Subpages are consecutive.
// Choosing a shorter translation clamps to the last part of the event.
inline int translate(int page,const Cues& from,unsigned count,const Cues& to,unsigned next){
    if(page<0)return page;
    if(unsigned(page)>=count)return -2;
    unsigned event=from.event[page],part=0;
    while(part<unsigned(page)&&from.event[page-part-1]==event)++part;
    unsigned i=0;
    while(i<next&&to.event[i]<event)++i;
    if(i==next||to.event[i]!=event)return -2;
    while(part&&i+1<next&&to.event[i+1]==event){++i;--part;}
    return int(i);
}
#if defined(FEZ_LAUNCHER)||defined(FEZ_HOST_CARDS)
__attribute__((noinline)) inline bool villageScript(){
    Active primary;
    alignas(4) Cues base;
    auto& lang=active.lang;
    auto& dst=captions;
    if(!primary.select()||!readCues(primary.lang,base)||!readCues(lang,dst.local))return false;
    alignas(4) char16_t letter[256];
    if(!sector(end()-lang.script+sizeof(Cues),letter,512)||letter[159])return false;
    memcpy(dst.letter,letter,sizeof dst.letter);
    for(unsigned i=0;i<primary.lang.pages;i++){
        int id=translate(i,base,primary.lang.pages,dst.local,lang.pages);
        if(id<0)return false;
        dst.at[i]=id;
    }
    dst.at[primary.lang.pages]=lang.pages;
    dst.part=0;
    return true;
}
#endif
#if !defined(FEZ_LAUNCHER)
__attribute__((noinline)) inline bool story(fez::Game& g,const Language* old){
    auto& lang=active.lang;
    if(old&&old->code==lang.code)return true;
    if(old&&(g.page>=0||g.tour.nextPage>=0)){
        alignas(4) Cues before,after;
        if(!readCues(*old,before)||!readCues(lang,after))return false;
        int now=translate(g.page,before,old->pages,after,lang.pages);
        int next=translate(g.tour.nextPage,before,old->pages,after,lang.pages);
        if(now<-1||next<-1)return false;
        g.page=now;g.tour.nextPage=next;
    }
    // Only the pages and Geezer's text vary. Leave the map, waypoints
    // and other level data in place. The letter lives in the writable
    // permanent RAM area populated by WorldBank::boot.
    unsigned pos=end()-lang.script+sizeof(Cues);
    alignas(4) char16_t letter[256];
    auto& s=g.story;
    static_assert(sizeof(s.pages)==Limit*444&&sizeof(s.pages)%512==0);
    unsigned bytes=(lang.pages*sizeof(fez::Page)+511)&~511u;
    if(!sector(pos,letter,512)||letter[159]||!sector(pos+512,s.pages,bytes))return false;
    memcpy(const_cast<char16_t*>(g.letterText),letter,320);
    s.count=lang.pages;
    for(unsigned i=0;i<lang.pages;i++){
        auto& p=s.pages[i];
        if(!p.group||!p.topLines||p.topLines>4)return false;
        s.waitBefore[i]=p.group==fez::DotIntro&&(p.focus&0x100u);
        if(s.waitBefore[i])p.focus&=~0x100u;
    }
    if(g.page>=0)g.promptAt=s.pages[g.page].promptDelay();
    return true;
}
#endif
inline bool credits(Ink* dst,unsigned age){
    int y=192-int(age/2);
    unsigned count=active.lang.credits;
    for(unsigned i=0;i<count&&y<192;i++,y+=48)if(y>-48)stamp(dst,Credits+i,0,y);
    return y>=0;
}
inline unsigned settingsRows(bool skip){return 2+skip+active.multiple();}
inline bool introRow(unsigned row,bool skip){return skip&&row==2;}
inline bool settings(Ink* dst,unsigned cursor,bool skip,unsigned zoom,unsigned large){
    if(!sheet(Settings,dst,true))return false;
    unsigned rows[]={ZoomFirst+zoom,Reading+large,skip?SkipIntro:LanguageName,LanguageName};
    unsigned n=settingsRows(skip);
    int top=100-int(n*22)/2;
    for(unsigned i=0;i<n;++i)stamp(dst,ItemLine+2*rows[i]+(i==cursor),0,top+22*i);
    return true;
}
#ifdef FEZ_FULL
inline bool begin(bool cold){
    unsigned code=languageCode();
    if(cold){
        Eeprom disk;disk.begin();code=disk.preference();
        worldZoom()=zoomLevel(disk.preference(true));
    }
    if(!active.select(code))return false;
    languageCode()=active.lang.code;
    return true;
}
inline bool rotate(int delta){
    top.id=~0u;
    return active.select(active.lang.code,delta);
}
// Both menus edit the same three options. Keep a draft so opening and
// closing settings never creates a file, even on legacy per-room saves.
struct SettingsEdit {
    unsigned initial=0,value=0;
    void start(unsigned fallback=0){
        initial=value=worldZoom()<=LastZoom?worldZoom():fallback;
    }
    bool change(unsigned row,int delta){
        if(!row)value=zoomMove(value,delta);
        else if(row==1)largeHints()^=1;
        else return rotate(delta);
        return true;
    }
    bool commit(){
        if(languageCode()==active.lang.code&&value==initial)return true;
        Eeprom disk;disk.begin();
        if(languageCode()!=active.lang.code){
            if(!disk.remember(active.lang.code)){
                active.select(languageCode());
                return false;
            }
            languageCode()=active.lang.code;
        }
        if(value!=initial){
            if(!disk.remember(zoomCode(value),true))return false;
            worldZoom()=initial=value;
        }
        return true;
    }
};
#endif
}
#pragma GCC pop_options
#endif

