// Bake the actual LCD compositor in the supplied port. No font or art
// conversion runs on the handheld during a frame.
#include "panel.hpp"
#include "cards.hpp"
#include "counter_art.hpp"
#include "paint.hpp"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include <array>
#include <map>
#include <lz4hc.h>
#define FEZ_HOST_CARDS
namespace village {}
#include "panels.hpp"
#include "lcd_text.hpp"
using namespace fez;
using namespace std;
static Game g;
static Panel ui;
static uint32_t tile[512*256];
static array<cards::Image,cards::Count> indexPage;
static map<vector<uint8_t>,unsigned> shared;
static vector<uint8_t> bytes;
static unsigned assets=0;
static bool verify=false;
static uint64_t checkedPixels=0;
static uint16_t pixel(unsigned p){
    return (p&255)<128?0:32768|((p>>27)&31)|((p>>14)&992)|((p>>1)&31744);
}
static unsigned at(int x,int y){return tile[Canvas::offset(x,y)];}
static unsigned aligned(unsigned n){return (n+511)&~511u;}
static unsigned appendData(const void* ptr,unsigned size){
    unsigned start=bytes.size();
    auto src=static_cast<const uint8_t*>(ptr);
    bytes.insert(bytes.end(),src,src+size);
    bytes.resize(aligned(bytes.size()));
    return start;
}
static vector<uint8_t> pack(const vector<uint16_t>& pixels){
    vector<uint8_t> result;
    for(unsigned base=0;base<pixels.size();base+=cards::Chunk){
        unsigned n=min<unsigned>(pixels.size()-base,cards::Chunk)*2;
        auto raw=reinterpret_cast<const char*>(pixels.data()+base);
        char block[2*cards::Chunk];
        int length=LZ4_compress_HC(raw,block,n,n,9);
        auto src=length>0&&unsigned(length)<n?block:raw;
        if(src==raw)length=n;
        result.push_back(length&255);result.push_back(length>>8);
        result.insert(result.end(),src,src+length);
    }
    return result;
}
template<class F> void emit(unsigned n,int w,int h,F sample){
    assert(n<cards::Count&&!indexPage[n].w&&w>0&&w<=256&&h>0&&h<=192);
    vector<uint16_t> pixels(w*h);
    for(int y=0;y<h;y++)for(int x=0;x<w;x++)pixels[y*w+x]=sample(x,y);
    if(verify){
        auto image=cards::lookup(n);
        if(image.w!=w||image.h!=h)fprintf(stderr,"UI size mismatch %u/%u (%dx%d vs %dx%d)\n",cards::active.index,n,int(image.w),int(image.h),w,h);
        assert(image.w==w&&image.h==h);
        unsigned consumed=0;
        bool ok=cards::read(image,[&](unsigned at,uint16_t* p,unsigned length){
            assert(consumed==at&&at+length<=pixels.size());
            assert(!memcmp(p,pixels.data()+at,length*2));
            consumed+=length;
        });
        assert(ok&&consumed==pixels.size());
        checkedPixels+=consumed;
        indexPage[n]=image;
        ++assets;return;
    }
    bool raw=n==cards::Mail+1||n==cards::LargeMail+1;
    auto stream=raw?vector<uint8_t>():pack(pixels);
    uint8_t sectors=0;
    if(raw||aligned(stream.size())>=aligned(pixels.size()*2)){
        auto p=reinterpret_cast<const uint8_t*>(pixels.data());
        stream.assign(p,p+2*pixels.size());
    }else sectors=aligned(stream.size())/512;
    auto r=shared.emplace(std::move(stream),unsigned(bytes.size()));
    const auto& data=r.first->first;
    if(r.second)appendData(data.data(),data.size());
    indexPage[n]={r.first->second,uint16_t(w),uint8_t(h),sectors};
    ++assets;
}
static void region(unsigned n,int w,int h,int u=0,int v=0){
    assert(w<=244&&h<=192);
    int top=h>184?(h-184)/2:0;
    emit(n,w,h-2*top,[&](int x,int y){return pixel(at(u+x,v+y+top));});
}
// The saving symbol rotates separately in the launcher. Keep every
// glyph on the LCD grid, including when a translation needs extra lines.
static void saveNotice(Canvas& c){
    bool tall=!ui.smallCount;
    constexpr int width=226, height=96;
    auto wrap=[&](bool keepBreaks){
        vector<u16string> lines;
        u16string s=ui.text(Label::SaveIndicator);
        if(!keepBreaks)std::replace(s.begin(),s.end(),u'\n',u' ');
        for(size_t start=0;start<s.size();){
            auto end=s.find(u'\n',start);
            for(auto& row:ds_text::lines(c,s.substr(start,end-start),tall,width))
                lines.push_back(row);
            if(end==s.npos)break;
            start=end+1;
        }
        return lines;
    };
    auto lines=wrap(true);
    if(lines.size()>5)lines=wrap(false);
    assert(!lines.empty()&&lines.size()<=6);
    int pitch=lines.size()>5?14:16;
    int y=40-(int(lines.size())-1)*pitch/2;
    for(const auto& row:lines){
        int w=lineWidth(c,row.c_str(),tall);
        assert(w>0&&w<=width);
        readingLine(c,128-w/2,y,row.c_str(),0x15141c,tall);
        y+=pitch;
    }
    int ink=0;
    for(int y=0;y<height;y++)for(int x=0;x<256;x++)if(at(x,y)&255){
        assert(x>=8&&x<248&&y>0&&y<height-1);
        ++ink;
    }
    assert(ink>40);
    emit(cards::SaveNotice,256,height,[](int x,int y){return pixel(at(x,y));});
}
static void screen(unsigned id);
#include "handheld.hpp"
static void screen(unsigned id){emit(id,256,192,screenPixel);}
static void menu(unsigned id,Screen page,int row,bool paused=false){
    auto& f=g.flow;f.screen=page;f.choice=row;f.paused=paused;f.time=2;
    ui.menu(tile,g);
    screen(id);
}
static void menus(){
    using S=Screen;
    auto& f=g.flow;
    for(unsigned enabled=0;enabled<3;enabled++){
        f.store.slots[0].flags=enabled;
        if(enabled==2)f.store.slots[0].flags=Save::Used;
        f.store.slots[0].history.global=enabled==2?WorldHistory::CanPlus:0;
        for(int i=0;i<5+int(enabled==2);++i)menu(cards::Main+6*enabled+i,S::Main,i);
    }
    f.store.slots[0]={};
    for(int i=0;i<4;i++){
        menu(cards::Pause+i,S::Pause,i,true);
        menu(cards::Help+i,S::Options,i);
        if(i<3)menu(cards::HelpPaused+i,S::Options,i,true);
    }
    for(int i=0;i<3;i++){
        menu(cards::Slots+i,S::Slots,i);
        menu(cards::Slots+3+i,S::CopyTo,i);
        for(unsigned used=0;used<2;used++){
            f.store.slots[0].flags=used;
            menu(cards::Management+i+3*used,S::Management,i);
        }
    }
    Screen notices[]={S::ConfirmNew,S::ConfirmExit,S::ConfirmClear,S::ConfirmReturn,S::Change};
    for(int i=0;i<5;i++)menu(cards::Confirm+i,notices[i],0,i>=3);
    for(int a=0;a<=10;++a)for(int b=0;b<=10;++b)for(int i=0;i<2;++i){
        f.store.sound=a;f.store.music=b;
        menu(cards::Audio+2*(11*a+b)+i,S::Audio,i);
    }
}
int main(int argc,char** argv){
    verify=argc==5&&!strcmp(argv[4],"--verify");
    assert(argc==4||verify);
    if(verify)cards::archivePath=argv[2];
    auto open=[&](const char* n){auto f=fopen((string(argv[1])+"/"+n+".bin").c_str(),"rb");assert(f);return f;};
    FILE* f=open("panel");assert(ui.read(f));fclose(f);
    f=open("story");assert(g.story.read(f));fclose(f);
    Canvas c{ui,tile};
    auto art=[&](unsigned id,Art a,int w,int h){
        c.clear();c.image(a,0,0,w,h);
        emit(id,w,h,[](int x,int y){return pixel(at(x,y));});
    };
    art(cards::Stars,Art::Stars,256,192);
    art(cards::Prompt,Art::Prompt,8,8);
    art(cards::MapArt,Art::MapFront,178,178);
    art(cards::Cover,Art::Cover,128,128);
    for(int i=0;i<11;i++){
        auto kind=i==0?Art::Cube:i==1?Art::Anti:i==2?Art::Key:Art(unsigned(Art::Parts1)+i-3);
        const auto& picture=ui.picture(kind);
        emit(cards::Icons+i,51,51,[&](int x,int y){
            return pixel(counterArt::sample(picture,x,y,25,6));
        });
    }
    f=open("navigation");unsigned h[3];assert(fread(h,sizeof h,1,f)==1&&h[0]==0x394d4e46);
    Sequence parts[12];
    struct NavTile {uint16_t x,y,w,h;} tiles[15];
    assert(fread(parts,sizeof parts,1,f)==1&&fread(tiles,sizeof tiles,1,f)==1);
    Room room;room.info.atlas=1024;
    Painter mesh(room,128,128);
    mesh.v.resize(h[1]);mesh.ix.resize(h[2]);
    assert(fread(mesh.v.data(),sizeof(Vertex),h[1],f)==h[1]);
    assert(fread(mesh.ix.data(),2,h[2],f)==h[2]&&!fseek(f,256*512,SEEK_CUR));
    vector<uint16_t> atlas(1024*1024);assert(fread(atlas.data(),2,atlas.size(),f)==atlas.size());fclose(f);
    for(unsigned v:atlas)mesh.tex.push_back(((v>>11)*255/31<<24)|(((v>>6)&31)*255/31<<16)|
                                         (((v>>1)&31)*255/31<<8)|((v&1)*255));
    // Rasterize the actual inventory cube, including its recessed sockets.
    // The handheld projects these four sides while the player turns it.
    for(unsigned k=0;k<6;k++){
        unsigned part=k<4?0:k-3;
        int n=part?8:128;
        room.side=k<4?k:k==4?0:3;
        fill(mesh.canvas.begin(),mesh.canvas.end(),0);
        fill(mesh.depth.begin(),mesh.depth.end(),-1e9);
        auto vertex=[&](unsigned j){
            unsigned i=mesh.ix.at(j);auto v=mesh.v.at(i);
            auto p=mesh.point(i,1);
            Vec3 q{float(v.x),float(v.y),float(v.z)};
            p.x=n/2+room.across(q)/(part?8:4);
            p.y=n/2-q.y/(part?8:4);
            p.d=room.depth(q);
            return p;
        };
        auto seq=parts[part];
        for(unsigned j=seq.begin;j<seq.begin+seq.count;j+=3)
            mesh.triangle(vertex(j),vertex(j+1),vertex(j+2));
        emit(cards::Sides+k,n,n,[&](int x,int y){return mesh.canvas[y*128+x];});
    }
    // Pre-sample the postcard at 2.65 blocks in the native 16px view.
    // The local room IDs point to the exact same images used by the campaign.
    assert(cards::Preview+g.story.nodeCount<=cards::DoorKey&&cards::Node+g.story.nodeCount<=cards::Local);
    // Keep the source topology and include the one unknown room bordering
    // the first district. The 3D view can be opened in the tower before
    // the campaign overlay is loaded.
    vector<MapNode> district;
    vector<unsigned> index,all;
    for(unsigned i=0;i<g.story.nodeCount;i++){
        auto& n=g.story.nodes[i];all.push_back(i);
        if(n.level>Tower)continue;
        if(find(index.begin(),index.end(),n.parent)==index.end())index.push_back(n.parent);
        if(find(index.begin(),index.end(),i)==index.end())index.push_back(i);
    }
    // The tower uses a separate pack with no village interiors. Keep
    // the door and fragment masks in the local copy of each UV record.
    Room village;
    f=open("world");assert(village.read(f));fclose(f);
    unsigned bits=4,unlocked=0;
    uint16_t visited[Tower+1]{},pieces[Tower+1]{};
    for(unsigned j=0;j<9;++j){
        auto& door=village.doors[j];
        unsigned level=door.target;
        assert(level<=Tower&&!visited[level]);
        visited[level]=1u<<j;
        if(!door.key())unlocked|=1u<<j;
        for(auto id:index)if(g.story.nodes[id].level==level&&g.story.nodes[id].bits){
            assert(g.story.nodes[id].bits==1&&bits<8);
            pieces[level]=1u<<bits++;
        }
    }
    assert(bits==8&&unlocked==383);
    pieces[World]=15;
    pieces[Tower]=255;
    for(unsigned i:index){
        MapNode n=g.story.nodes[i];
        auto parent=find(index.begin(),index.end(),n.parent);
        n.parent=parent==index.end()?district.size():unsigned(parent-index.begin());
        n.x=i;n.y=n.level<=Tower?visited[n.level]:0;
        n.w=n.level<=Tower?pieces[n.level]:0;
        n.h=n.level==World?unlocked:0;
        district.push_back(n);
    }
    assert(district.size()==12&&district.front().level>Tower);
    emit(cards::Roads,sizeof(MapNode)/2,district.size(),[&](int x,int y){
        uint16_t word;
        memcpy(&word,reinterpret_cast<const uint8_t*>(&district[y])+2*x,2);
        return word;
    });
    auto sample=[&](unsigned i,unsigned x,unsigned y,unsigned w){
            auto& n=g.story.nodes[i];
            unsigned u=n.x+(2*x+1)*n.w/(2*w),v=n.y+(2*y+1)*n.h/(2*w);
            unsigned t=atlas.at(Canvas::offset(u,v)+(v/8)*4096);
            return t&1?0x8000|(t>>11)|((t>>1)&992)|((t<<9)&31744):0x8000;
    };
    auto photos=[&](unsigned id,const vector<unsigned>& list){
        emit(id,256,list.size(),[&](int x,int y){
            return sample(list[y],x&15,x>>4,16);
        });
    };
    photos(cards::Photos,all);
    photos(cards::DistrictPhotos,index);
    auto marker=tiles[2];
    assert(marker.w>=20&&marker.h>=120);
    emit(cards::MapSymbols,10,60,[&](int x,int y){
        unsigned u=marker.x+2*x+1,v=marker.y+2*y+1;
        unsigned t=atlas.at(Canvas::offset(u,v)+(v/8)*4096);
        return t&1?0x8000|(t>>11)|((t>>1)&992)|((t<<9)&31744):0u;
    });
    for(unsigned i=0;i<g.story.nodeCount;i++){
        auto& n=g.story.nodes[i];
        auto view=[&](unsigned x,unsigned y,unsigned w){return sample(i,x,y,w);};
        emit(cards::Node+i,64,64,[&](int x,int y){return view(x,y,64);});
        constexpr int size=cards::PreviewSize;
        emit(cards::Preview+i,size,size,[&](int x,int y){return view(x,y,size);});
        if(n.level<=Tower)indexPage[cards::Local+n.level]=indexPage[cards::Preview+i];
    }
    {
        Room r;
        auto map=openFile(string(argv[1])+"/world.bin","rb");
        auto texture=openFile(string(argv[1])+"/world-atlas.bin","rb");
        assert(gomez.load(argv[1])&&r.read(map.get()));
        Painter paint(r,map.get(),texture.get());
        auto key=r.frame(DoorHint,0);
        constexpr int size=cards::PreviewSize;
        emit(cards::DoorKey,size,size,[&](int x,int y){
            x-=(size-12)/2;y-=(size-12)/2;
            if(unsigned(x)>=12||unsigned(y)>=12)return uint16_t(0x8000);
            auto ink=pixel(paint.texel(key.x+(2*x+1)*key.w/24,key.y+(2*y+1)*key.h/24));
            return ink?ink:uint16_t(0x8000);
        });
    }
    static_assert(LanguageCount==cards::Languages);
    cards::Catalog book{};
    static array<decltype(indexPage),LanguageCount> directories{};
    g.flow.store.language=LanguageCount;
    assert(ui.changeLanguage(g,argv[3]));
    book.magic=book.Magic;
    book.mask=g.flow.store.languageMask;
    book.primary=ui.language;
    auto common=indexPage;
    for(unsigned id=0;id<LanguageCount;++id)if(book.mask&(1u<<id)){
        indexPage=common;
        g.flow=Flow{};
        g.flow.store.language=id;
        assert(ui.changeLanguage(g,argv[3])&&ui.language==id);
        if(verify){
            auto code=fez::Languages[id];
            assert(cards::active.select(code[0]|unsigned(code[1])<<8));
            assert(cards::active.index==id&&cards::active.lang.pages==g.story.count);
        }
        dsControls(ui);
        // LowerScreen uses its own star field and an atlas-sampled map.
        uint8_t lcd[320*240*3];
        for(int i=0;i<3;i++){
            LowerScreen page{};page.page=i?LowerScreen::Paper:LowerScreen::Legend;page.focus=i==2;
            page.draw(lcd,ui,g,nullptr);
            emit(cards::Legend+i,256,192,[&](int x,int y){
                if(auto ink=ds_text::layer[Canvas::offset(x,y)])return pixel(ink);
                auto p=lcd+3*(x*320/256*240+239-y*240/192);
                return pixel((unsigned(p[2])<<24)|(p[1]<<16)|(p[0]<<8)|255);
            });
        }
        unsigned mail=0;
        for(unsigned i=0;i<g.story.count;i++){
            auto& p=g.story.pages[i];
            if(p.group==Letter)mail=i;
            for(int big=0;big<2;++big){
                auto b=ds_text::speech(ui,tile,p,big);
                region((big?cards::Big:cards::Dialogue)+i,b.w,b.h);
            }
        }
        assert(g.story.pages[mail].group==Letter);
        // Keep the original handwriting and reveal order, including spaces.
        // Replace a full bitmap read per character with a single sector of
        // OBJ pixel offsets and one common ink. A completes the whole letter.
        for(unsigned base:{cards::Mail,cards::LargeMail}){
            auto draw=[&](unsigned i){return ui.bubble(tile,g.story.pages[mail],i,base==cards::LargeMail);};
            auto b=draw(0);
            region(base,b.w,b.h);
            int w=indexPage[base].w,h=indexPage[base].h;
            std::vector<uint16_t> previous(256*h),ink(159*256);
            unsigned last=0;
            for(unsigned n=0;n<160;n++){
                auto frame=draw(n);
                assert(frame.w==b.w&&frame.h==b.h);
                for(int y=0;y<h;y++)for(int x=0;x<w;x++){
                    unsigned k=y*256+x;
                    auto color=pixel(at(x,y+(b.h-h)/2));
                    if(n&&color!=previous[k]){
                        auto row=&ink[(n-1)*256];
                        unsigned count=row[0]&0x7fff;
                        assert(count<254&&(!count||row[1]==color));
                        row[1]=color;row[2+count]=k;
                        row[0]=0x8000|(count+1);last=n;
                    }
                    previous[k]=color;
                }
            }
            assert(last);
            emit(base+1,256,last,[&](int x,int y){return ink[y*256+x];});
            region(base+2,b.w,b.h);
        }
        for(unsigned i=0;i<unsigned(Label::None);i++){
            if(i<unsigned(Label::Map_Title)||i==unsigned(Label::GEEZER_LETTER))continue;
            for(int big=0;big<2;++big){
                auto b=ds_text::scroll(ui,tile,Label(i),big);
                for(int y=0;y<b.h-8;y++)for(int x=0;x<b.w;x++){
                    auto ink=at(x,128+y);if(ink&255)tile[Canvas::offset(x,y+4)]=ink;
                }
                region((big?cards::LargeScroll:cards::Scroll)+i,b.w,b.h);
            }
        }
        c.clear(96);
        saveNotice(c);
        c.clear(24);
        auto start=ui.text(Label::SplashStart);
        // Match Panel::splash's anchor at (250,192) and its minimum
        // text X of 138 in the same 0.70 projection as the FEZ mesh.
        // On the DS this leaves five pixels after the right edge of F.
        constexpr int left=85,mid=163,space=164;
        bool tall=!ui.smallCount&&lineWidth(c,start,true)<=space;
        auto rows=ds_text::lines(c,start,tall,space);
        assert(!rows.empty()&&rows.size()<=2);
        int y=rows.size()==1?6:1;
        for(const auto& row:rows){
            int width=lineWidth(c,row.c_str(),tall);
            int x=std::max(left,mid-width/2);
            assert(x+width<=249);
            readingLine(c,x,y,row.c_str(),0x282636,tall);
            y+=10;
        }
        for(int j=0;j<20;++j)for(int i=0;i<256;++i)
            assert(!(at(i,j)&255)||(i>=left&&i<250));
        emit(cards::StartPrompt,256,20,[](int x,int y){return pixel(at(x,y));});
        menus();
        auto& lang=book.entries[id];
        lang.code=unsigned(fez::Languages[id][0])|(unsigned(fez::Languages[id][1])<<8);
        lang.pages=g.story.count;
        lang.credits=dsMenus();
        auto message=ui.text(Label::GEEZER_LETTER);
        while(lang.letters<159&&message[lang.letters])++lang.letters;
        cards::Cues cues{};
        vector<Page> script;
        for(unsigned i=0;i<lang.pages;i++){
            cues.event[i]=ui.eventIds[i];
            cues.delay[i]=unsigned(g.story.pages[i].promptDelay()/Tick);
            script.push_back(g.story.pages[i]);
            if(g.story.waitBefore[i])script.back().focus|=0x100u;
        }
        lang.script=appendData(&cues,sizeof cues);
        appendData(message,160*sizeof(char16_t));
        appendData(script.data(),script.size()*sizeof(Page));
        directories[id]=indexPage;
        printf("%s %u pages, %u credit strips, %zu bytes\n",fez::Languages[id],lang.pages,lang.credits,bytes.size());
        fflush(stdout);
    }
    if(verify){
        printf("Native LCD: %d line breaks, widest line %d, max %d scroll rows, %d Zu columns\n",
               ds_text::wrapped,ds_text::maxInk,ds_text::mostRows,ds_text::columns);
        printf("UI readback: %u assets, %llu LCD pixels match\n",assets,(unsigned long long)checkedPixels);
        return 0;
    }
    unsigned total=bytes.size()+512+__builtin_popcount(book.mask)*cards::Directory;
    for(unsigned i=0;i<LanguageCount;i++)if(book.mask&(1u<<i)){
        auto& dst=directories[i];
        for(auto& d:dst)if(d.w)d.back=total-d.back;
        auto& lang=book.entries[i];
        lang.directory=total-appendData(dst.data(),cards::Directory);
        lang.script=total-lang.script;
    }
    book.length=total;
    appendData(&book,sizeof book);
    assert(total==bytes.size());
    f=fopen(argv[2],"wb");assert(f&&fwrite(bytes.data(),1,total,f)==total&&fclose(f)==0);
    printf("%u assets, %zu distinct, %u region nodes, %u bytes\n",assets,shared.size(),g.story.nodeCount,total);
}
