#pragma once
// Only the DS-specific commands lack a label in the source panel.
// The language name, text size, buttons, actions, menus, credits and
// spoken pages all come from the selected language in the input copy.
// Both the controls page and the map guide use these DS inputs. The
// original stick pictures collapse to two identical squares at 8 pixels.
static void dsControls(Panel& font){
    static constexpr const char16_t* look[]={
        u"Drag on the lower screen to look around. Release to reset the view.",
        u"Для обзора ведите стилусом по нижнему экрану.",
        u"Fais glisser le stylet sur l’écran tactile pour regarder autour de toi.",
        u"Trascina lo stilo sullo schermo inferiore per guardarti intorno.",
        u"Bewege den Stift auf dem Touchscreen, um dich umzusehen.",
        u"Desliza el lápiz por la pantalla inferior para mirar a tu alrededor.",
        u"Arrasta o estilete no ecrã tátil para olhar em volta.",
        u"下画面をタッチして周囲を見回す。",
        u"아래 화면을 터치하여 주변을 둘러보세요.",
        u"按住下螢幕來四處觀看。"
    };
    static_assert(sizeof look/sizeof look[0]==LanguageCount);
    auto text=[&](Label key,const char16_t* message){
        auto* dst=font.strings[unsigned(key)];
        unsigned i=0;
        for(;message[i];i++){
            auto ch=message[i];
            // Some FEZ 1.12 Latin fonts contain only the straight apostrophe.
            if(ch==u'\u2019'&&!font.find(ch))ch=u'\'';
            assert(i<159&&(ch==u' '||keyGlyph(ch)||font.find(ch)));
            dst[i]=ch;
        }
        dst[i]=0;
    };
    text(Label::LOOKAROUND,look[font.language]);
    if(font.language==9)text(Label::SplashStart,u"按下\ue000開始");
    auto icon=[&](Art id,const char* shape){
        auto& pic=font.pictures[unsigned(id)];
        assert(pic.w==16&&pic.h==16&&strlen(shape)==64);
        for(int y=0;y<16;y++)for(int x=0;x<16;x++){
            auto* p=pic.pixels.data+4*(y*16+x);
            char ch=shape[y/2*8+x/2];
            p[0]=ch=='+'?109:255;p[1]=ch=='+'?211:255;p[2]=255;p[3]=ch=='.'?0:255;
        }
    };
    icon(Art::LS,"..###..." "..###..." "###.###." "##...##."
                  "###.###." "..###..." "..###..." "........");
    icon(Art::RS,"......##" ".....###" "....###." "...###.."
                  "..###..." "..##...." ".+......" "++++++..");
}
struct Handheld {
    const char16_t *skip,*save;
};
static constexpr Handheld handheld[]={
    {u"SKIP INTRO",u"COULD NOT SAVE"},
    {u"ПРОПУСТИТЬ ВСТУПЛЕНИЕ",u"НЕ УДАЛОСЬ СОХРАНИТЬ ИГРУ"},
    {u"PASSER L'INTRO",u"ÉCHEC DE LA SAUVEGARDE"},
    {u"SALTA L'INTRO",u"SALVATAGGIO NON RIUSCITO"},
    {u"INTRO ÜBERSPRINGEN",u"SPEICHERN FEHLGESCHLAGEN"},
    {u"OMITIR INTRO",u"NO SE PUDO GUARDAR"},
    {u"PULAR INTRODUÇÃO",u"ERRO AO SALVAR"},
    {u"最初をスキップ",u"セーブできません"},
    {u"시작 건너뛰기",u"저장할 수 없습니다"},
    {u"跳過開始",u"無法存檔"}
};
static_assert(sizeof handheld/sizeof handheld[0]==LanguageCount);

static uint16_t screenPixel(int x,int y){
    if(auto p=ds_text::layer[Canvas::offset(x,y)])return pixel(p);
    unsigned best=0;
    for(int v=y*240/192;v<(y+1)*240/192;v++)
        for(int u=x*400/256;u<(x+1)*400/256;u++)best=max(best,at(u,v));
    return pixel(best);
}
static constexpr const char16_t* readIssue[]={
    u"COULD NOT LOAD AREA",u"ОШИБКА ЧТЕНИЯ ЛОКАЦИИ",u"ERREUR DE CHARGEMENT",
    u"ERRORE DI CARICAMENTO",u"LADEFEHLER",u"ERROR DE CARGA",u"ERRO AO CARREGAR",
    u"ロードできません",u"불러오기 실패",u"無法讀取區域"
};
static_assert(sizeof readIssue/sizeof readIssue[0]==LanguageCount);

static unsigned dsMenus(){
    using L=Label;
    using namespace cards;
    auto& labels=handheld[ui.language];
    LcdMenu c{ui,tile};
    auto frame=[&](Screen screen){
        auto& f=g.flow;f.screen=screen;f.choice=0;f.paused=false;f.time=2;
        ui.menu(tile,g);
        c.clearInterior();
        for(int j=41;j<210;j++)for(int i=11;i<389;i++)tile[Canvas::offset(i,j)]=0;
    };
    frame(Screen::Settings);screen(Settings);
    // Keep the 3DS layout with the key assignments of each DS overlay.
    for(unsigned early=0;early<2;++early){
        frame(Screen::Controls);
        c.rowWidth=111;
        struct Row { const char16_t *key,*name; };
        Row row[]={
            {u"\ue008",ui.text(L::ControlsMove)},{u"\ue009",ui.text(L::ControlsLook)},
            {u"\ue000",ui.text(L::ControlsJump)},{u"\ue002",ui.text(L::ControlsAction)},
            {u"\ue001",ui.text(L::ControlsTalk)},{u"\ue003",ui.text(L::ControlsInventory)},
            {u"L",ui.text(L::ControlsRotateLeft)},{u"R",ui.text(L::ControlsRotateRight)},
            {u"SELECT",ui.text(L::Map_Title)},{u"START",ui.text(L::ControlsPause)}
        };
        // Retain the donor's row order and alignment. A longer DS shortcut
        // or a wide localized caption may need a second line in its column.
        auto width=[&](Row r){return r.name?c.width(r.key)+6+c.width(r.name):0;};
        auto split=[&](int j){return width(row[j&~1])+width(row[j|1])+10>360;};
        bool tall=false;
        for(int j=0;j<10;j+=2)if(split(j))tall=true;
        for(int j=0;j<10;j++){
            auto r=row[j];
            if(!r.name)continue;
            int y=tall?54+j/2*30:57+j/2*25;
            if(split(j)&&width(r)>175){
                int center=j&1?293:107;
                assert(c.width(r.name)<=179);
                c.centered(center,y-6,r.key);
                c.centered(center,y+8,r.name);
            }else{
                int x=j&1?min(231,380-width(r)):20;
                if(j&1){
                    x=max(x,split(j)?199:30+width(row[j-1]));
                    assert(x+width(r)<=380);
                }
                c.label(x,y,r.key,0xffffff);
                c.label(x+c.width(r.key)+6,y,r.name,0xffffff);
            }
        }
        screen(Controls+early);
        c.rowWidth=217;
    }
    c.clear();c.centered(200,88,labels.save);
    c.centered(200,132,ui.text(L::MenuBackWithGlyph));
    screen(SaveError);
    for(unsigned id:{SaveWarning,AreaWarning}){
        auto text=id==SaveWarning?labels.save:readIssue[ui.language];
        for(auto p=text;*p;++p)if(*p!=' '&&!ui.find(*p)){
            fprintf(stderr,"missing warning glyph %04x in %s, id %u\n",*p,fez::Languages[ui.language],id);
            abort();
        }
        assert(c.width(text)<=394);
        c.clear();c.centered(200,5,text);
        emit(id,256,18,screenPixel);
    }
    c.clear();c.centered(200,5,ui.text(L::CorruptedFileTitle),0xbfbfbf);
    emit(BadSlot,256,18,screenPixel);

    u16string scale=ui.setting(Setting::Text);
    bool comma=ui.language>=1&&ui.language<=6;
    auto unit=ui.find(u'×')?u"×":u"x";
    u16string world=ui.setting(Setting::Scale);
    world+=u"  ";
    auto original=ui.language==1?u"ОРИГИНАЛ":ui.setting(Setting::Original);
    if(c.width((world+original).c_str())>350)original=ui.setting(Setting::ShortOriginal);
    const u16string items[]={
        world+original,world+u"2"+unit,labels.skip,
        scale+u"  1"+unit,scale+(comma?u"  1,4":u"  1.4")+unit,ui.setting(Setting::Language)
    };
    static_assert(sizeof items/sizeof items[0]==cards::ItemCount);
    for(unsigned i=0;i<cards::ItemCount;++i){
        auto label=items[i].c_str();
        for(auto p=label;*p;++p)if(*p!=' '&&!ui.find(*p)){
            fprintf(stderr,"missing DS glyph %04x in %s, row %u\n",*p,fez::Languages[ui.language],i);
            abort();
        }
        int w=c.width(label);
        assert(w<=350);
        for(unsigned selected=0;selected<2;++selected){
            c.clear();
            c.centered(200,8,label);
            if(selected){
                int left=200-w/2-9,right=left+w+18;
                for(int j:{1,24})c.rect(left,j,right-left,1,0xffffff);
                for(int j:{left,right-1})c.rect(j,1,1,24,0xffffff);
                if(i!=SkipIntro){
                    if(i!=ZoomFirst)c.label(left-19,8,u"<",0xffffff);
                    if(i!=ZoomLast)c.label(right+6,8,u">",0xffffff);
                }
            }
            emit(ItemLine+2*i+selected,256,21,screenPixel);
        }
    }

    // Project the donor's own credits timeline including its FEZ logo,
    // extra spacing above headings and reversed lettering. Each strip
    // fits in the same streaming window as dialogue.
    unsigned height=142;
    for(unsigned i=0;i<ui.creditCount;i++)height+=ui.credits[i].heading?43:18;
    unsigned strips=(height+59)/60;
    assert(strips<=256);
    for(unsigned i=0;i<strips;i++){
        if(!(i%4)){
            auto& f=g.flow;f.screen=Screen::Credits;f.paused=false;
            f.time=(240.25f+float(i*60))/31;
            ui.menu(tile,g);
        }
        emit(Credits+i,256,48,[&](int x,int y){return screenPixel(x,y+(i%4)*48);});
    }
    return strips;
}

