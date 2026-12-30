#pragma once
#include "../village/translations.hpp"
#include <stddef.h>
#include "../village/stylus.hpp"

#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
namespace village {
inline unsigned controller(){
    return (~IO16(0x04000130)&1023)|((IO32(0x023e4000)&3)<<10);
}
struct Pause {
    enum Result {Continue,Bag,Look,Skip,Menu,Slots,Title};
    enum Page {Home,Help,Controls,Settings,Volume,Credits,Leave,Error,LanguageError};
    Page page=Home;
    unsigned cursor=0,last=8,time=0;
    Result exitTo=Menu;
    bool district,skip,canLook,canBag,resumeOnly=false;
    cards::SettingsEdit edit;
    Pause(bool early,bool intro,bool glasses,bool inventory,unsigned fallback=0):
        district(early),skip(intro),canLook(glasses),canBag(inventory){edit.start(fallback);}
    void open(Page next,unsigned row=0){page=next;cursor=row;time=0;}
    unsigned rows()const{
        switch(page){
        case Home:return 4;
        case Help:return 3;
        case Settings:return cards::settingsRows(skip);
        case Volume:return 2;
        default:return 1;
        }
    }
    void back(){
        if(page==Controls||page==Settings||page==Volume)open(Help,unsigned(page)-Controls);
        else open(Home,page==Help?1:page==Credits?2:3);
    }
    template<class Canvas> void paint(Canvas& c){
        unsigned card=cards::Count;
        if(page==Home)card=cards::Pause+cursor;
        if(page==Help)card=cards::HelpPaused+cursor;
        if(page==Leave)card=cards::Confirm+(exitTo==Slots?4:3);
        if(page==Volume)card=cards::Audio+2*(11*volumeLevel()+musicLevel())+cursor;
        if(card!=cards::Count){
            cards::sheet(card,c.p);
            return;
        }
        cards::stars(c.p);
        if(page==Controls)cards::sheet(cards::Controls+district,c.p,true);
        else if(page==Credits){
            if(!cards::credits(c.p,time))back();
        }else if(page==Settings){
            cards::settings(c.p,cursor,skip,edit.value,largeHints());
        }else cards::sheet(cards::SaveError,c.p,true);
    }
    template<class Canvas,class Save> Result run(Canvas& canvas,Sound& sound,Save save){
        WAKE9(5,0);
        sound.play(Fx::Appear);
        WAKE9(6,0);
        unsigned old=IO16(0x0400006c),display=IO32(0x04000000);
        unsigned backdrop=IO16(0x05000000);
        last=controller();
        bool dirty=true,first=true;
        Result result=Continue;
        for(;;){
            if(first)WAKE9(7,0);
            sound.music.stream(sound.music.current,page==Volume?86:31);
            if(dirty||page==Credits){
                if(first)WAKE9(8,0);
                if(resumeOnly){
                    if(!cards::resumeSheet(canvas.p))break;
                }else paint(canvas);
                if(first)WAKE9(9,0);
                cards::top.frame(canvas.p,first);first=dirty=false;
                WAKE9(10,0);
            }else blank();
            ++time;
            unsigned now=controller(),hit=now&~last;last=now;
            if(lidOpened()){WAKE9(11,0);continue;}
#if defined(FEZ_WAKE_DIAG) && !defined(FEZ_RETAIL)
            if(WAKE_TRACE->arm9==10)WAKE9(11,0);
#endif
            if(!hit)continue;
            if(resumeOnly){
                if(hit&(1|2|8))break;
                continue;
            }
            dirty=true;
            if(page==Settings&&(hit&10)&&!edit.commit()){edit.value=edit.initial;open(LanguageError);continue;}
            if(hit&8)break;
            if(hit&2){
                if(page==Home)break;
                back();sound.play(Fx::Cancel);continue;
            }
            if(page==Home&&canLook&&(hit&1024)){result=Look;break;}
            if(page==Home&&canBag&&(hit&2048)){result=Bag;break;}
            if(page==Home&&(hit&4)){exitTo=Menu;open(Leave);continue;}
            if(hit&192){cursor=(cursor+rows()+((hit&64)?-1:1))%rows();sound.play(Fx::CursorUp);continue;}
            if(page==Settings&&(hit&49)){
                bool intro=cards::introRow(cursor,skip);
                if((hit&1)&&(!cursor||intro)){
                    if(!edit.commit()){edit.value=edit.initial;open(LanguageError);continue;}
                    sound.play(Fx::Confirm);
                    if(intro){result=Skip;break;}
                    back();
                }else if(!intro){
                    if(!edit.change(cursor,hit&32?-1:1))open(LanguageError);
                    sound.play(Fx::CursorUp);
                }
                continue;
            }
            if(page==Volume&&(hit&48)){
                auto& v=cursor?musicLevel():volumeLevel();
                if((hit&32)&&v)--v;
                if((hit&16)&&v<10)++v;
                if(!cursor)sound.play(Fx::CursorUp);
                continue;
            }
            if(!(hit&1))continue;
            sound.play(Fx::Confirm);
            if(page==Home){
                if(!cursor)break;
                if(cursor==1){open(Help);continue;}
                if(cursor==2){open(Credits);continue;}
                exitTo=Menu;open(Leave);
            }else if(page==Leave||page==Error){
                if(!save()){open(Error);continue;}
                result=exitTo;break;
            }else if(page==Help)open(Page(Controls+cursor));
            else if(page!=Volume)back();
        }
        WAKE9(12,0);
        blank();cards::top.hide();
        IO16(0x05000000)=backdrop;
        IO32(0x04000000)=display&~0x1000u;
        IO16(0x0400006c)=old;
        sound.play(Fx::Cancel);
        return result;
    }
};
}
#pragma GCC pop_options
