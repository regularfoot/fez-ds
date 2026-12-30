#include "loading.hpp"
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <vector>
using namespace village;
int main(int argc,char** argv){
    assert(argc==3);
    startup::Font page{};
    // The full pack moves to a separately readable bank. Keep the error
    // font available even if the ROM path cannot be opened in DSi mode.
    auto* f=fopen(argv[1],"rb");static Pack source;
    assert(f&&fread(&source,1,sizeof source,f)==sizeof source);
    assert(source.glyphCount>0&&source.glyphCount<=2048);
    page.glyphs=source.glyphCount;
    std::vector<LetterShape> alphabet(page.glyphs);
    assert(fseek(f,source.font,SEEK_SET)==0&&fread(alphabet.data(),sizeof(LetterShape),page.glyphs,f)==page.glyphs);
    fclose(f);
    auto* out=fopen(argv[2],"wb");
    assert(out&&fwrite(&page,1,sizeof page,out)==sizeof page);
    assert(fwrite(alphabet.data(),sizeof(LetterShape),page.glyphs,out)==page.glyphs);
    // fallback() sets Pack::font and Pack::glyphCount in the same arena.
    assert(ftell(out)<=long(offsetof(Pack,font)));
    assert(fclose(out)==0);
}

