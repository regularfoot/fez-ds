#pragma once
#include "travel.hpp"
#include "canvas.hpp"
#include "slots.hpp"
#include "cards.hpp"

namespace village {
// The same region cards, symbols and character advances as the 3DS lower LCD.
struct RegionMap {
    Pixel* p;
    const Pack& data;
    static constexpr Pixel space=RGB(0x080714),wire=RGB(0x645e80),lit=RGB(0xffdb64);
    const LetterShape& glyph(char16_t c) const {
        auto list=data.get<LetterShape>(data.font);
        unsigned lo=0,hi=data.glyphCount;
        while(lo<hi) {
            unsigned k=(lo+hi)/2;
            if(list[k].code<c)lo=k+1;else hi=k;
        }
        return list[lo<data.glyphCount&&list[lo].code==c?lo:0];
    }
    int width(const char16_t* s) const {
        int n=0;
        while(*s)n+=glyph(*s++).advance;
        return n;
    }
    void text(int cx,int y,const char16_t* s,Pixel color,bool small=false) const {
        int scale=small?2:1;
        int x=cx-width(s)/(2*scale),pen=0;
        for(;*s;s++) {
            auto& g=glyph(*s);
            for(int j=0;j<g.height;j+=scale)for(int i=0;i<g.width;i+=scale) {
                if(!(g.rows[j]&(1u<<i)))continue;
                int u=x+(pen+g.left+i)/scale,v=y+(g.top-8+j)/scale;
                if(unsigned(u)<256&&unsigned(v)<192)p[v*256+u]=color;
            }
            pen+=g.advance;
        }
    }
    void icon(int x,int y,int index) const {
        int size=index<2?32:16;
        auto src=data.get<Pixel>(data.icons)+(index<2?index*1024:2048+(index-2)*256);
        for(int j=0;j<size;j++)for(int i=0;i<size;i++,src++)
            if(*src)p[(y+j)*256+x+i]=*src;
    }
    void stars() const {
        B(0,0,256,192,space);
        unsigned seed=92011;
        for(int i=0;i<275;i++){
            seed=1664525u*seed+1013904223u;
            spark(p,seed>>24,((seed>>13)&255)*3/4,!(i%43),
                i%7?RGB(0x4c4466):i%3?RGB(0xc8cdff):RGB(0xb5859e));
        }
    }
    void node(int index,int cx,int cy,int size,bool visible,bool current) const {
        if(!size||unsigned(size)>cards::NodeSample::Max)return;
        int x=cx-size/2,y=cy-size/2,w=64;
        int n=current?2:1;
        B(x-n,y-n,size+2*n,size+2*n,current?lit:visible?Pixel(WHITE):wire);
        B(x,y,size,size,space);
        if(!visible)return;
        Pixel tile[64*64];
        auto block=data.drawings[index];
        packed::decode(data.get<uint8_t>(block.src),block.packed,reinterpret_cast<uint8_t*>(tile),sizeof tile);
        cards::NodeSample tex(size);
        for(int j=0;j<size;j++){
            if(unsigned(y+j)>=192)continue;
            auto row=tile+w*tex.at[j];
            for(int i=0;i<size;i++)if(unsigned(x+i)<256)p[(y+j)*256+x+i]=row[tex.at[i]];
        }
    }
    void region(const Travel& g,int entry) const {
        constexpr int x=150,y=75;
        if(g.tower()){
            B(x,38,1,39,WHITE);
            node(0,x,22,32,true,false);
            node(Homes,x,91,88,true,true);
        }else if(!g.outside){
            int home=g.wakingRoom()?int(data.home):g.visit;
            B(x,38,1,39,WHITE);
            node(Homes,x,22,32,true,false);
            node(home,x,91,88,true,true);
        } else {
            // Fan out the nine direct MapTree children in four directions.
            for(int k=0;k<Homes;k++) {
                int side=k%4;
                int n=(Homes+3-side)/4,t=(2*(k/4)-n+1)*16;
                int dx=(side&1)?(side==1?65:-65):t;
                int dy=(side&1)?t:(side==0?-54:54);
                bool seen=(g.visited&(1u<<k))!=0;
                Pixel c=k==entry?lit:seen?Pixel(WHITE):wire;
                if(side&1)B(x+(dx<0?dx:0),y+dy,dx<0?-dx:dx,1,c);
                else B(x+dx,y+(dy<0?dy:0),1,dy<0?-dy:dy,c);
                node(k,x+dx,y+dy,26,seen,k==entry);
            }
            node(Homes,x,y,64,true,true);
        }
        unsigned parts=0;
        for(int i=0;i<8;i++)parts+=(g.bits()>>i)&1;
        icon(5,40,0);icon(5,83,1);
        char16_t amount[]={char16_t('0'+parts),u'/',u'8',0};
        text(47,54,amount,WHITE,true);
        amount[0]='0'+g.keysHeld();amount[1]=0;
        text(47,95,amount,WHITE);
        if(g.anti){
            unsigned n=0;
            for(unsigned k=g.anti;k;k>>=1)n+=k&1;
            char16_t counter[]={u'А',u'Н',u'Т',u'И',u' ',char16_t('0'+n),0};
            text(32,123,counter,lit,true);
        }
    }
    void talk(const Travel& g) const {
        bool story=g.scene==Travel::Talk||g.scene==Travel::Meeting;
        auto& line=story?g.line():g.speech();
        // Long pages in Dot's tour take up to six rows on the DS.
        char16_t split[6][48]{};
        int n=0,pos=0,pixels=0;
        for(auto s=line.text;*s;){
            auto end=s;int w=0;
            while(*end&&*end!=' ')w+=glyph(*end++).advance;
            int gap=pos?glyph(' ').advance:0;
            if(pos&&(pixels+gap+w>216||pos+(end-s)+1>=48)){
                if(n==5)break;
                ++n;pos=pixels=gap=0;
            }
            if(pos)split[n][pos++]=' ';
            while(s!=end&&pos<47)split[n][pos++]=*s++;
            pixels+=gap+w;s=end;
            while(*s==' ')++s;
        }
        int pad=n>3?(n-3)*7:0;
        text(128,28-pad,line.name,lit);
        B(12,56-pad,232,72+2*pad,WHITE);B(16,52-pad,224,80+2*pad,WHITE);
        for(int j=0;j<7;j++)B(128-j,45+j-pad,2*j+1,1,WHITE);
        for(int i=0;i<=n;i++)text(128,87-n*9+18*i,split[i],space);
        if(story){
            int pages=g.scene==Travel::Talk?data.script.dotCount:data.script.elderCount;
            B(38,152,180,2,wire);
            B(38,152,180*(g.scriptPage+1)/pages,2,lit);
            text(128,171,u"A  ДАЛЬШЕ       START  ПРОПУСТИТЬ",WHITE,true);
            return;
        }
        int pages=g.actor(g.speaker).pages;
        for(int i=0;i<pages;i++)diamond(p,128+(2*i-pages+1)*6,150,2,i==g.page?lit:wire);
        icon(94,166,2);text(136,171,g.page+1<pages?u"ДАЛЬШЕ":u"ЗАКРЫТЬ",WHITE,true);
    }
    static const char16_t* title(unsigned location) {
        switch(location){
        case School2D:case School:return u"ШКОЛА";
        case Kitchen2D:case Kitchen:return u"КУХНЯ";
        case AbandonedA:return u"ЗАБРОШЕННЫЙ ДОМ I";
        case AbandonedB:return u"ЗАБРОШЕННЫЙ ДОМ II";
        case AbandonedC:return u"ЗАБРОШЕННЫЙ ДОМ III";
        case Parlor2D:case Parlor:return u"ГОСТИНАЯ";
        case Boiler:return u"КОТЕЛЬНАЯ";
        case Geezer2D:case GeezerHouse:return u"ДОМ ГИЗЕРА";
        case Tower:return u"БОЛЬШАЯ БАШНЯ";
        case Core:return u"ЯДРО ПАМЯТИ";
        case Village:
        case World:return u"ДЕРЕВНЯ";
        default:return u"ДОМ ГОМЕЗА";
        }
    }
    void paint(const Travel& g,int entry,int npc,int chest) const {
        stars();
        if(g.scene==Travel::Reading){
            auto paper=data.get<unsigned>(data.script.stationery);
            for(int y=0;y<192;y++)for(int x=0;x<162;x++){
                unsigned c=paper[y*162+x],reveal=c>>16;
                if(c&65535)p[y*256+47+x]=reveal&&g.age/4>=reveal?RGB(0x362f25):Pixel(c);
            }
            icon(218,160,2);return;
        }
        if(g.scene==Travel::Talk||g.scene==Travel::Meeting){talk(g);return;}
        if(g.scene!=Travel::Free){
            bool mail=g.scene==Travel::Delivery;
            if(mail){
                B(91,67,74,45,lit);B(94,70,68,39,RGB(0xfff0c2));
                for(int i=0;i<34;i++){
                    B(94+i,70+i*2/3,2,2,RGB(0xcd8d4a));
                    B(160-i,70+i*2/3,2,2,RGB(0xcd8d4a));
                }
                diamond(p,128,92,6,RGB(0xe44c34));
            }else{
                for(int i=0;i<3;i++)diamond(p,128,87,27-8*i,i==0?Pixel(WHITE):i==1?RGB(0x6ee5ed):RGB(0xaf6df0));
            }
            text(128,32,mail?u"ПИСЬМО ГИЗЕРА":g.scene==Travel::Gift?u"ФЕСКА":u"ТОЧКА",lit);
            text(128,165,u"START  ПРОПУСТИТЬ",WHITE,true);
            return;
        }
        if(g.readMap){
            auto paper=data.get<Pixel>(data.pagesOfMap);
            for(int y=0;y<128;y++)for(int x=0;x<256;x++){
                auto c=paper[(x>>7)*4096+(y>>1)*64+((x&127)>>1)];
                if(c)p[(y+28)*256+x]=c;
            }
            text(128,173,u"B  ЗАКРЫТЬ",WHITE);
            return;
        }
        if(g.speaker>=0&&!g.approaching){talk(g);return;}
        if(g.prologue()&&!g.flat()){
            text(128,34,title(g.house.info.location),lit);
            if(!g.door()&&entry>=0)text(128,133,u"ВВЕРХ  В ДЕРЕВНЮ",WHITE);
            return;
        }
        if(g.flat()){
            text(128,34,u"ДЕРЕВНЯ",lit);
            if(g.looseKey)icon(211,18,1);
            text(128,73,g.mailRead?u"НАЙДИ ГИЗЕРА":u"ТЕБЕ ПИСЬМО",WHITE);
            text(128,100,g.mailRead?u"ПОДНИМИСЬ НА ВЕРШИНУ":u"ПРОВЕРЬ ПОЧТОВЫЙ ЯЩИК",WHITE,true);
            if(g.player.carrying)text(128,133,u"X  ПОСТАВИТЬ    ВВЕРХ + X  БРОСИТЬ",lit,true);
            else text(128,133,g.letterNearby()?u"B  ЧИТАТЬ":g.vaseNearby()?u"X  ПОДНЯТЬ":npc>=0||g.elderNearby()?u"B  ГОВОРИТЬ":u"A  ПРЫЖОК",lit);
            text(128,171,g.saveError?u"ОШИБКА СОХРАНЕНИЯ":u"START  ПАУЗА    Y  ИНВЕНТАРЬ",WHITE,true);
            return;
        }
        region(g,entry);
        if(g.look.active){
            text(128,150,u"ВИД ОТ ПЕРВОГО ЛИЦА",lit);
            text(128,175,u"КРЕСТОВИНА  ОБЗОР    X  ВЫХОД",WHITE,true);
            return;
        }
        auto name=title(g.outside&&entry>=0?g.world.doors[entry].target:g.room().info.location);
        text(128,150,name,lit,width(name)>236);
        const char16_t* help=u"ВЛЕВО  ВПРАВО    A  ПРЫЖОК";
        if(g.door()||g.direction)help=u"";
        else if(g.toast)help=u"КЛЮЧ ПОЛУЧЕН";
        else if(chest>=0)help=u"ВВЕРХ  ОТКРЫТЬ СУНДУК";
        else if(g.tunnel())help=u"ВВЕРХ  ПРОЙТИ ЧЕРЕЗ КАМИН";
        else if(entry==Homes)help=g.gateOpen?u"ВВЕРХ  В БАШНЮ":g.cubes()?u"ДВЕРЬ ОТКРЫВАЕТСЯ":u"НУЖЕН 1 КУБ";
        else if(g.tower()&&entry==0)help=u"ВВЕРХ  В ДЕРЕВНЮ";
        else if(g.tower()&&entry==1)help=g.cubes()>=2?u"ВВЕРХ  В ЯДРО ПАМЯТИ":u"НУЖНО 2 КУБА";
        else if(g.locked(entry))help=u"НУЖЕН КЛЮЧ";
        else if(entry>=0&&npc>=0)help=u"ВВЕРХ  ДВЕРЬ    B  ГОВОРИТЬ";
        else if(entry>=0)help=g.outside?u"ВВЕРХ  ВОЙТИ":u"ВВЕРХ  ВЫЙТИ";
        else if(npc>=0)help=u"B  ГОВОРИТЬ";
        else if(g.player.hanging>=0)help=u"ВВЕРХ  ПОДТЯНУТЬСЯ    ВНИЗ  ОТПУСТИТЬ";
        else if(g.hasMap&&g.room().info.location==Boiler)help=u"Y  ВЕЩИ    R  КАРТЫ СОКРОВИЩ";
        else if(!g.wakingRoom())help=u"X  ОЧКИ   Y  ВЕЩИ   START  ПАУЗА";
        if(g.saveError)help=u"ОШИБКА СОХРАНЕНИЯ";
        if(g.mediaError)help=u"ОШИБКА ЧТЕНИЯ ЛОКАЦИИ";
        text(128,175,help,WHITE,true);
    }
};
}
