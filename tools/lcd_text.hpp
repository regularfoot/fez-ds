#pragma once
// Build-time adaptation. Keep the donor's font rasterizers and menu logic in
// this translation unit. Only the furniture is sampled from the 400px canvas.
// Text for the 256px LCD has its own layer and integer pixel advances.
#include "panel.cpp"

namespace ds_text {
using namespace fez;
using std::u16string;
using std::vector;
static uint32_t layer[512*256];
static constexpr int limit=220;
static int wrapped=0,columns=0,mostRows=0,maxInk=0;
static void checkLine(const Canvas& c,const u16string& s,bool large,int maximum){
    int w=lineWidth(c,s.c_str(),large);
    assert(w<=maximum);
    maxInk=std::max(maxInk,w);
}
static bool breakable(char16_t ch){
    return ch>=0x3000&&ch<0xe000;
}
// Balance the final two lines. Prefer a space over breaking a word. Avoid
// orphaned punctuation, including in Japanese and Chinese without spaces.
static vector<u16string> lines(const Canvas& c,u16string s,bool large,int maximum=limit){
    vector<u16string> out;
    while(!s.empty()){
        if(lineWidth(c,s.c_str(),large)<=maximum){out.push_back(s);break;}
        size_t last=0,best=0;
        int cost=100000;
        for(size_t n=1;n<=s.size();++n){
            int w=lineWidth(c,s.substr(0,n).c_str(),large);
            if(w>maximum)break;
            last=n;
            if(n>=s.size())break;
            if(s[n]!=u' '&&!breakable(s[n])&&!breakable(s[n-1])&&!c.zu)continue;
            if(u16string(u"、。！？：；」』）…!?.,:)]").find(s[n])!=u16string::npos)continue;
            if(u16string(u"([{「『（").find(s[n-1])!=u16string::npos)continue;
            int rest=lineWidth(c,s.c_str()+n+(s[n]==u' '),large);
            int score=rest>maximum?2*maximum-w:std::abs(w-rest);
            if(n>=2&&s[n-2]==u' '&&s[n]==u' '&&!keyGlyph(s[n-1]))score+=52;
            if(score<cost){cost=score;best=n;}
        }
        assert(last);
        if(!best)best=last;
        out.push_back(s.substr(0,best));
        s.erase(0,best);
        while(!s.empty()&&s.front()==u' ')s.erase(0,1);
        ++wrapped;
    }
    for(auto& row:out)checkLine(c,row,large,maximum);
    return out;
}
static u16string join(const vector<u16string>& rows,char16_t separator=u'\n'){
    u16string s;
    for(auto& row:rows){if(!s.empty())s+=separator;s+=row;}
    return s;
}
static Bubble scroll(Panel& font,uint32_t* tile,Label id,bool large){
    Canvas c{font,tile};
    auto* label=font.strings[unsigned(id)];
    u16string orig(label),s=orig;
    // The donor has line breaks for a wider display. Preserve the wording,
    // reflow for this face, then let its own scroll painter draw both curls.
    for(auto& ch:s)if(ch==u'\n')ch=u' ';
    auto rows=lines(c,s,large);
    u16string fit=join(rows);
    assert(!fit.empty()&&fit.size()<160);
    mostRows=std::max(mostRows,int(rows.size()));
    std::copy(fit.begin(),fit.end(),label);label[fit.size()]=0;
    auto b=font.scroll(tile,id,large);
    std::copy(orig.begin(),orig.end(),label);label[orig.size()]=0;
    assert(b.w<=244&&b.h<=100);
    return b;
}
static Bubble speech(const Panel& font,uint32_t* tile,const Page& p,bool large){
    if(p.group==Letter)return font.bubble(tile,p,159,large);
    Canvas c{font,tile,p.zu()};
    if(p.below()){
        // Preserve the vertical Zu script and column order at the compact
        // native scale, including when the regular dialogue is enlarged.
        c.clear(192);
        vector<u16string> rows;
        int h=31;
        for(unsigned j=0;j<p.topLines;j++){
            for(auto& s:lines(c,p.upper[j],false,125)){
                rows.push_back(s);
                h=std::max(h,10+lineWidth(c,s.c_str(),false));
            }
        }
        int w=10+8*int(rows.size());
        assert(w<=244&&h<=140);
        c.rect(2,0,w-4,h,0);c.rect(0,2,w,h-4,0);c.rect(1,1,w-2,h-2,0);
        int x=w-6;
        for(auto& row:rows){
            int pen=0;
            for(char16_t ch:row)if(auto* g=font.find(ch,true)){
                for(int j=0;j<g->height;j+=2)for(int k=0;k<g->width;k+=2)
                    if(g->rows[j]&(1u<<k))c.pixel(x-(g->top-1+j)/2,5+(pen+g->left+k)/2,0xffffff);
                pen+=g->advance;
            }
            x-=8;++columns;
        }
        return {w,h,false};
    }
    vector<u16string> rows;
    for(unsigned j=0;j<p.topLines;j++){
        auto r=lines(c,p.upper[j],large);
        rows.insert(rows.end(),r.begin(),r.end());
    }
    // Leave authored short lines intact. If several have overflowed, reflow
    // this page only. The original pages, speaker and timing never change.
    if(rows.size()>p.topLines+1&&!p.zu()){
        u16string text;
        for(unsigned j=0;j<p.topLines;++j){
            if(j&&!text.empty()&&(!breakable(text.back())||!breakable(p.upper[j][0])))text+=u' ';
            text+=p.upper[j];
        }
        rows=lines(c,text,large);
    }
    c.clear(192);
    int pad=large?9:6;
    int pitch=p.zu()?(large?14:7):font.smallCount?(large?17:12):large?12:9;
    int w=41,h=std::max(16,int(rows.size())*pitch+7);
    for(auto& row:rows)w=std::max(w,lineWidth(c,row.c_str(),large)+2*pad);
    assert(w<=244&&h<=174);
    c.rect(8,0,w-16,h,0);c.rect(0,8,w,h-16,0);
    c.image(Art::NW,0,0,8,8);c.image(Art::NE,w-8,0,8,8);
    c.image(Art::SW,0,h-8,8,8);c.image(Art::SE,w-8,h-8,8,8);
    c.image(Art::Tail,w/2-3,h,4,4);
    int y=p.zu()?4:5;
    for(auto& row:rows){
        readingLine(c,(w-lineWidth(c,row.c_str(),large))/2,y,row.c_str(),0xffffff,large);
        y+=pitch;
    }
    return {w,h+4,large};
}
}

namespace fez {
struct LcdMenu final:Canvas {
    LcdMenu(const Panel& p,uint32_t* pixels):Canvas{p,pixels}{}
    static LcdMenu lower(const Panel& font,uint8_t* pixels){
        LcdMenu c(font,nullptr);c.lcd=pixels;
        memset(ds_text::layer,0,sizeof ds_text::layer);
        return c;
    }
    void clear(int height=240){
        Canvas::clear(height);
        memset(ds_text::layer,0,sizeof ds_text::layer);
    }
    void clearInterior(){
        for(int y=33;y<168;++y)for(int x=7;x<249;++x)ds_text::layer[offset(x,y)]=0;
    }
    int rowWidth=217;
    bool readingFace(const char16_t* s)const{
        return !font.smallCount&&lineWidth(*this,s,true)<=rowWidth;
    }
    int width(const char16_t* s)const{
        return lcd?(lineWidth(*this,s,readingFace(s))*5+3)/4:(lineWidth(*this,s,readingFace(s))*25+15)/16;
    }
    void label(int x,int y,const char16_t* s,unsigned rgb,int scale=1){
        if(!*s)return;
        if(lcd&&std::u16string(s)==u"ZL ZR")s=u"\ue000 \ue002";
        Canvas ink{font,ds_text::layer};
        bool big=readingFace(s);
        int size=lineWidth(ink,s,big);
        int mid=(x*2+width(s)*scale)*(lcd?10:8)/25;
        int top=(y*4+2)/5+4*scale;
        // Only a short one-line title is doubled. This is pixel replication
        // on both axes with no fractional scaling of strokes or accents.
        if(scale==2&&size<=113){
            static uint32_t stripe[512*32];
            Canvas tmp{font,stripe};tmp.clear(32);
            readingLine(tmp,0,10,s,rgb,big);
            for(int j=0;j<32;++j)for(int i=0;i<size;++i)
                if(auto p=stripe[offset(i,j)])ink.rect(mid-size+2*i,top+2*(j-10)-(big?7:5),2,2,p>>8);
            return;
        }
        int left=std::max(5,std::min(251-size,mid-size/2));
        if(size>246){
            fprintf(stderr,"LCD width %d in language %u at %d,%d\n",size,font.language,x,y);
            abort();
        }
        readingLine(ink,left,top-(big?3:2),s,rgb,big);
    }
    void centered(int x,int y,const char16_t* s,unsigned rgb=0xffffff,int scale=1,int step=18){
        while(*s){
            auto begin=s;
            while(*s&&*s!=u'\n')++s;
            std::u16string line(begin,s);
            auto rows=ds_text::lines(*this,line,readingFace(line.c_str()),228);
            for(auto& row:rows){
                label(x-width(row.c_str())*scale/2,y,row.c_str(),rgb,scale);
                y+=step*scale;
            }
            if(*s)++s;
        }
    }
};
}
// This host-only specialization shares the original menu screens, ordering,
// strings, enabled choices and selector geometry. It never edits the input.
#define Canvas LcdMenu
#include "menu.cpp"
#undef Canvas

