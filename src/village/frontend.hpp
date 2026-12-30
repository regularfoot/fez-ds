#pragma once
#include "opening.hpp"
#include "menu_patch.hpp"
#include "save_indicator.hpp"
#include "translations.hpp"

#pragma GCC push_options
#pragma GCC optimize ("Os")
#if defined(__arm__) && !defined(__clang__)
#pragma GCC target ("thumb")
#endif
#include "loading.hpp"
namespace village {
namespace startup {
inline bool readWorld(){
    auto f=cartridge[7];
    unsigned base=reinterpret_cast<unsigned>(&world_data);
    if(f.pos%512||f.bytes<sizeof(Pack)||f.bytes>reinterpret_cast<unsigned>(world_end)-base)return false;
    auto dst=reinterpret_cast<uint8_t*>(&world_data);
    unsigned done=0;
    while(done<f.bytes){
        unsigned n=f.bytes-done;
        if(n>65536)n=65536;
        if(!card::read(f.pos+done,dst+done,n)&&!card::read(f.pos+done,dst+done,n))return false;
        done+=n;
    }
    return world_data.info.location==World;
}
inline Pack& fallback(Stage& arena){
    auto& font=*arena.at<Pack>(0);
    font.font=sizeof(startup::Font);
    font.glyphCount=arena.at<startup::Font>(0)->glyphs;
    return font;
}
}
// At startup the gameplay arenas are unused. The directory, decompression
// buffer and one complete LCD image all fit in Stage. No reserved heap.
struct Front {
    Stage& arena;
    Pixel* lower;
    Foley& sound;
    opening::Header& head;
    Pixel* image;
    uint16_t* stream;
    enum Page {Slots,Main,Options,Controls,Audio,Settings,Credits,Manage,Copy,Erase,NewGame,Exit,WriteError};
    struct Info {unsigned state,cubes,anti,time;bool plus=false;};
    Info saves[3]{};
    unsigned slot=0,choice=0,lastKeys=0,lastFrame=~0u,paper=0;
    Page page=Slots;
    cards::SettingsEdit edit;
    bool startPlus=false,finalCredits=false;
    bool plus()const{return saves[slot].plus;}
    unsigned mainRow()const{return plus()?2:saves[slot].state==1||saves[slot].state==2?0:1;}
    void leaveCredits(){go(Main,finalCredits?mainRow():3+unsigned(plus()));finalCredits=false;}
    int cursor=-1;
    Front(Stage& work,Pixel* buf,Foley& s):
        arena(work),lower(buf),sound(s),head(*work.at<opening::Header>(0)),
        image(work.at<Pixel>(opening::Directory)),stream(work.at<uint16_t>(opening::Directory+Area*2)){
        static_assert(opening::Directory+Area*2+opening::MaxFrame+12288<=WorkSize);
    }
    unsigned press(){
        unsigned held=(~IO16(0x04000130)&1023)|((IO32(0x023e4000)&3)<<10);
        unsigned hit=held&~lastKeys;lastKeys=held;return lidOpened()?0:hit;
    }
    bool frame(unsigned n){
        if(n>=opening::Total)return false;
        unsigned start=head.offset[n],end=n+1;
        if(start==lastFrame)return true;
        while(end<opening::Total&&head.offset[end]==start)++end;
        unsigned bytes=head.offset[end]-start;
        if(!bytes||start%512||bytes%512||bytes>opening::MaxFrame||
           start>cartridge[5].bytes||bytes>cartridge[5].bytes-start)return false;
        if(!card::read(cartridge[5].pos+start,stream,bytes)||
           !opening::unpack(stream,bytes/2,image))return false;
        lastFrame=start;return true;
    }
    void show(){
        paper^=1;
        copy(MAIN+paper*65536,image);
        blank();IO16(0x0400000e)=0x4084|(paper<<11);
    }
    __attribute__((noinline)) void redrawMenu(){
        auto visible=MAIN+paper*65536;
        MenuPatch changes;
        if(!changes.plan(visible,image)){show();return;}
        blank();
        changes.commit(visible,image);
    }
    void blankLower(){
        cards::clear(lower);
        blank();copy(SUB,lower);
    }
    __attribute__((noinline)) bool sequence(unsigned first=0){
        using namespace opening;
        constexpr unsigned lengths[]={23,195,113,150,195,0,300};
        for(int scene=first;scene<=6;scene++){
            if(scene==1)sound.play(Fx::Polytron,5);
            if(scene==3)sound.play(Fx::TrixelIn,5);
            if(scene==4)sound.play(Fx::Drone,5);
            if(scene==5)blankLower();
            if(scene==6){sound.play(Fx::LogoZoom,5);blankLower();}
            unsigned shown=~0u,elapsed=0;
            bool out=false;
            unsigned stamp=IO16(0x0400010c);
            while(!lengths[scene]||elapsed<lengths[scene]*546){
                if(scene>=5)sound.music.title();
                unsigned t=elapsed/546,hit=press();
                if(scene<5&&(hit&Restart)){scene=4;sound.stop(5);break;}
                if(scene>0&&scene<5&&(hit&(JumpKey|Slow|1024))){sound.stop(5);break;}
                if(scene==5&&t>=20&&(hit&(JumpKey|Restart)))break;
                if(scene==6&&(hit&(JumpKey|Restart)))break;
                if(scene==3&&t>=120&&!out){out=true;sound.play(Fx::TrixelOut,5);}
                unsigned n=scene==0?unsigned(Poly):scene==1?t/3:scene==2?unsigned(Trap):scene==3?Trixel+t/3:
                           scene==4?unsigned(Notice):scene==5?unsigned(LogoIdle):Flight+t/3;
                unsigned fade=0;
                if(scene==2||scene==4)fade=t<8?16-2*t:t+15>lengths[scene]?t+15-lengths[scene]:0;
                if(scene==5&&t<45)fade=16-t*16/45;
                if(shown!=head.offset[n]||(scene==4&&t!=paperTime)){
                    if(shown!=head.offset[n]){
                        lastFrame=~0u;
                        if(!frame(n))return false;
                        if(scene==4&&!cards::stamp(image,cards::SaveNotice,0,76))return false;
                        shown=head.offset[n];
                    }
                    if(scene==5)cards::stamp(image,cards::StartPrompt,0,141);
                    if(scene==4){
                        // Rotate only the icon. The notice stays pixel-aligned
                        // and does not reread the SD card on each spin.
                        paperTime=t;
                        cards::SaveIndicator::notice(image,t);
                    }
                    show();
                }else blank();
                IO16(0x0400006c)=fade?0x4000|fade:0;
                unsigned now=IO16(0x0400010c);
                elapsed+=(now-stamp)&65535;stamp=now;
            }
            IO16(0x0400006c)=0;
        }
        sound.stop(5);
        return true;
    }
    unsigned paperTime=~0u;
    void readInfo(unsigned id){
        lastFrame=~0u;profile()=id;
        Eeprom store;store.begin();
        auto& info=saves[id];info={};
        unsigned best=0;
        for(unsigned j=0;j<2;j++){
            Progress p{};
            if(!store.read(j,&p,sizeof p)){info.state=3;return;}
            if(p.valid()&&p.serial>best){
                best=p.serial;
                unsigned cubes=p.gold();
                info={1,cubes,unsigned(__builtin_popcount(p.anti)),p.clock/60};
            }else if(!info.state&&p.signature&&p.signature!=~0u)info.state=3;
        }
        best=0;
        for(unsigned j=2;j<=14;j+=12){
            auto raw=reinterpret_cast<campaign::Record*>(stream);
            if(!store.read(j,raw,16)){info.state=3;return;}
            if(raw->id!=campaign::JournalId||!raw->size||raw->size>sizeof raw->bytes||raw->serial<=best)continue;
            if(!store.read(j,raw,16+raw->size))continue;
            auto save=reinterpret_cast<Save*>(raw+1);
            if(raw->unpack(*save)){
                best=raw->serial;info={2,save->bits/8,save->anti,unsigned(save->seconds),
                                      bool(save->history.global&WorldHistory::CanPlus)};
            }
        }
    }
    bool clearSave(unsigned id){
        profile()=id;Eeprom disk;disk.begin();
        unsigned empty[8];memset(empty,255,sizeof empty);
        for(unsigned i=0;i<4;i++)if(!disk.write(i==3?14:i,empty,32))return false;
        readInfo(id);return !saves[id].state;
    }
    bool duplicate(unsigned dest){
        lastFrame=~0u;
        Eeprom disk;disk.begin();
        if(saves[dest].state||!saves[slot].state||dest==slot)return false;
        for(unsigned j=0;j<4;j++){
            unsigned at=j==3?14:j;
            auto data=reinterpret_cast<unsigned*>(stream);
            profile()=slot;
            if(!disk.read(at,data,j<2?96:3072))return false;
            unsigned len=96;
            if(j>=2){
                if(data[0]!=campaign::JournalId||data[2]>3056)continue;
                len=(16+data[2]+31)&~31u;
            }
            profile()=dest;
            for(int part=(len-1)/256;part>=0;--part){
                unsigned n=len-256*part;
                if(!disk.write(at+part,data+part*64,n<256?n:256))return false;
            }
        }
        readInfo(dest);
        return saves[slot].state==saves[dest].state;
    }
    void go(Page next,unsigned row=0){
        page=next;choice=row;cursor=-1;
        if(page==Settings)edit.start();
    }
    unsigned rows()const{
        switch(page){
            case Slots:case Copy:case Manage:return 3;
            case Main:return plus()?6:5;
            case Options:return 4;
            case Settings:return cards::settingsRows(false);
            case Audio:return 2;
            default:return 1;
        }
    }
    bool enabled(unsigned i)const{
        if(page==Main&&!i)return !plus()&&(saves[slot].state==1||saves[slot].state==2);
        if(page==Copy)return i!=slot&&!saves[i].state;
        if(page==Manage&&i)return saves[slot].state&&saves[slot].state!=3;
        return true;
    }
    void caption(){blankLower();}
    static void two(char16_t* out,unsigned n){
        out[0]=u'0'+n/10%10;out[1]=u'0'+n%10;
    }
    bool draw(unsigned credit){
        if(lastFrame!=head.offset[opening::Sky]){
            if(!frame(opening::Sky))return false;
            memcpy(stream,image,Area*2);
        }else memcpy(image,stream,Area*2);
        auto p=image;RegionMap c{p,world_data};
        constexpr Pixel white=0xffff;
        unsigned card=cards::Count;
        if(page==Main)card=cards::Main+6*(plus()?2:enabled(0)?1:0)+choice;
        if(page==Options)card=cards::Help+choice;
        if(page==Controls)card=cards::Controls;
        if(page==WriteError)card=cards::SaveError;
        if(page==Manage)card=cards::Management+3*enabled(1)+choice;
        if(page==Audio)card=cards::Audio+2*(11*volumeLevel()+musicLevel())+choice;
        if(page==NewGame||page==Exit||page==Erase)card=cards::Confirm+(page==NewGame?0:page==Exit?1:2);
        if(page==Slots||page==Copy)card=cards::Slots+(page==Copy?3:0)+choice;
        if(card!=cards::Count){
            if(!cards::sheet(card,p,true))return false;
            if(page==Slots||page==Copy)for(unsigned j=0;j<3;j++){
                auto a=saves[j];if(!a.state)continue;
                int y=65+35*j;
                for(int v=y-10;v<y+11;v++)for(int x=80;x<235;x++)p[v*256+x]=stream[v*256+x];
                if(a.state==3){cards::stamp(p,cards::BadSlot,28,y-9);continue;}
                for(int k=0;k<2;k++){
                    for(int u=0;u<256;u++)if(auto v=head.icons[k][u])p[(y-8+u/16)*256+84+36*k+u%16]=v;
                    char16_t n[]=u"00";two(n,k?a.anti:a.cubes);c.text(109+k*36,y-4,n,white,true);
                }
                char16_t t[]=u"00:00:00";two(t,a.time/3600);two(t+3,a.time/60%60);two(t+6,a.time%60);
                c.text(207,y-4,t,white,true);
            }
        }else if(page==Credits){
            if(!cards::credits(p,credit))leaveCredits();
        }else if(!cards::settings(p,choice,false,edit.value,largeHints()))return false;
        if(credit&&page!=Credits)redrawMenu();
        else show();
        return true;
    }
    void back(){
        if(page==Settings&&!edit.commit()){go(WriteError);return;}
        if(page==Slots||page==Main)go(Slots,slot);
        else if(page==Options)go(Main,2+unsigned(plus()));
        else if(page==Settings||page==Controls||page==Audio||page==Manage)
            go(Options,page==Controls?0:page==Settings?1:page==Audio?2:3);
        else if(page==Copy||page==Erase)go(Manage,page==Copy?1:2);
        else if(page==NewGame)go(Main,1);
        else if(page==Credits)leaveCredits();
        else go(Main,page==Exit?4+unsigned(plus()):mainRow());
    }
    bool accept(){
        switch(page){
            case Slots:slot=choice;go(Main,mainRow());break;
            case Main:
                if(choice==0)return true;
                if(choice==1){if(!saves[slot].state)return true;go(NewGame);}
                else if(plus()&&choice==2){startPlus=true;return true;}
                else if(choice==2+unsigned(plus()))go(Options);
                else if(choice==3+unsigned(plus()))go(Credits);
                else go(Exit);
                break;
            case Options:go(choice==0?Controls:choice==1?Settings:choice==2?Audio:Manage);break;
            case Manage:go(!choice?Slots:choice==1?Copy:Erase,!choice?slot:choice==1?(slot+1)%3:0);break;
            case Copy:if(duplicate(choice))go(Slots,choice);else go(WriteError);break;
            case Settings:
                if(!choice)back();
                else if(!edit.change(choice,1))go(WriteError);
                break;
            case NewGame:case Erase:
                if(choice)back();
                else if(!clearSave(slot))go(WriteError);
                else if(page==NewGame)return true;
                else go(Slots,slot);
                break;
            case Exit:
                if(choice)back();
                else {sound.play(Fx::ExitGame);if(sequence(5))go(Slots,slot);else go(WriteError);}
                break;
            default:back();break;
        }
        return false;
    }
    // The title graphics have been replaced by the bedroom at this point.
    // Match Flow::houseScale with BG3's inverse, 8.8 fixed-point transform.
    // Leave the simulation asleep until the camera arrives or the user skips.
    __attribute__((noinline)) void approach(Travel& game,Field* roomView=nullptr){
        auto target=MAIN+65536;
        unsigned native=game.wakeStep();
        if(roomView){
            // Unwrap the actual first gameplay frame into the hidden bank.
            // BG3 cannot wrap during the fly-in or the room repeats.
            roomView->clear();roomView->draw(game);
            native=roomView->step;
            for(int y=0;y<192;++y){
                auto row=roomView->ring+((roomView->top+y)&255)*256;
                for(int x=0;x<256;++x)
                    target[y*256+x]=row[(roomView->left+x)&255];
            }
        }else{
            copy(target,backdrop(game.zoom,arena.bytes));
            Stamp pose{};pose.locate(game.house,game);
            pose.paint(*arena.at<Metadata>(images*Area*sizeof(Pixel)),target);
        }
        for(unsigned j=Area;j<65536;j++)target[j]=0;
        *reinterpret_cast<volatile Pixel*>(0x05000000)=0;
        IO16(0x0400106c)=0x8010;
        sound.play(Fx::ZoomIn,5);
        (void)press();
        for(unsigned t=0;t<=360;t++){
            if(press()&(JumpKey|Restart)){sound.stop(5);t=360;}
            float u=(360-t)/360.f;
            unsigned scaled=unsigned(native*(1+199*u*u*u)+.5f);
            unsigned step=scaled>32767?32767:scaled;
            blank();
            IO16(0x0400000e)=0x4884;
            IO32(0x04000030)=step;IO32(0x04000034)=step<<16;
            IO32(0x04000038)=128*(256-step);IO32(0x0400003c)=96*(256-step);
            IO16(0x0400006c)=t<180?0x8000|(16-t*16/180):0;
        }
        blank();
        if(!roomView)camera(game.zoom,screenX(game.house,game.house.across(game.player.pos),scales[layer(game.zoom)]),native);
        IO16(0x0400006c)=0;
        IO16(0x0400106c)=0;
        for(unsigned i=0;i<Area;i++)lower[i]=0x8000;
        copy(SUB,lower);
    }
    __attribute__((noinline)) bool run(unsigned where){
        if(!card::read(cartridge[5].pos,&head,opening::Directory)||head.magic!=opening::Code||head.lines>256)return false;
        IO16(0x0400010c)=0;IO16(0x0400010e)=0x83;
        slot=profile();
        for(unsigned j=0;j<3;j++)readInfo(j);
        profile()=slot;
        blankLower();
        if(where==campaign::Cold||where==campaign::BackToTitle){
            if(!sequence(where==campaign::Cold?0:5))return false;
        }
        else{
            press();
            finalCredits=where==campaign::EndCredits;
            if(finalCredits)go(Credits);
            else if(where==campaign::SaveFailure)go(WriteError);
            else if(where==campaign::PickSlot)go(Slots,slot);
            else go(Main,mainRow());
        }
        sound.play(Fx::Appear);
        unsigned age=0;
        bool redraw=true;
        do{
            if(!finalCredits)sound.music.title();
            if(!age){caption();redraw=true;}
            int was=cursor;
            if(redraw||page==Credits){
                auto before=page;
                if(!draw(age))return false;
                if(page!=before){age=0;continue;}
                redraw=was!=cursor;
            }else blank();
            age++;
            unsigned hit=press();if(!hit)continue;
            if(hit&(Up|Down)){
                int delta=hit&Up?-1:1;
                choice=(choice+rows()+delta)%rows();sound.play(delta<0?Fx::CursorUp:Fx::CursorDown);
                redraw=true;continue;
            }
            if(page==Settings&&(hit&(Left|Right))){
                if(!edit.change(choice,hit&Left?-1:1))go(WriteError);
                redraw=true;sound.play(Fx::CursorUp);continue;
            }
            if(page==Audio&&(hit&(Left|Right))){
                unsigned vol=choice?musicLevel():volumeLevel();
                if((hit&Left)&&vol)--vol;
                if((hit&Right)&&vol<10)++vol;
                if(!choice){volumeLevel()=vol;sound.play(Fx::CursorUp);}
                else musicLevel()=vol;
                redraw=true;continue;
            }
            if(hit&Slow){
                if(page==Slots){if(!sequence(5))return false;go(Slots,slot);}
                else back();
                sound.play(Fx::Cancel);age=0;
            }else if(hit&(JumpKey|Restart)){
                if((hit&Restart)&&(page==NewGame||page==Erase||page==Exit))continue;
                if(!enabled(choice)){sound.play(Fx::Denied);continue;}
                sound.play(Fx::Confirm);
                if(accept())break;
                age=0;
            }
        }while(true);
        profile()=slot;
        MUSIC_IPC->target=0;
        sound.play(Fx::StartGame);
        if(!saves[slot].state||startPlus){
            blankLower();
            sound.play(Fx::Stars,5);
            unsigned stamp=IO16(0x0400010c),elapsed=0;
            while(elapsed<151*3*546){
                sound.music.stream(0,0);
                if(press()&(JumpKey|Restart))break;
                unsigned n=opening::Journey+elapsed/(3*546);
                if(lastFrame!=head.offset[n]){
                    if(!frame(n))return false;
                    show();
                }else blank();
                unsigned now=IO16(0x0400010c);
                elapsed+=(now-stamp)&65535;stamp=now;
            }
            sound.stop(5);
        }
        for(unsigned k=0;k<=16;k++){
            sound.music.stream(0,0);blank();
            IO16(0x0400006c)=IO16(0x0400106c)=0x8000|k;
        }
        IO16(0x0400000e)=0x4084;
        IO16(0x0400106c)=0;
        return true;
    }
};
}
#pragma GCC pop_options
