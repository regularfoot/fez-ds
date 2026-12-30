// Convert playback from the user's local project. All sequencing, timing,
// gains and track choices remain in the supplied game's audio player.
#include "audio.hpp"
#include <cassert>
#include <cstdlib>
using namespace fez::audio;
static Mixer player;
int main(int argc,char** argv){
    assert(argc==7&&player.open(argv[1],0));
    int id=atoi(argv[2]);
    unsigned frames=atoi(argv[6]);
    Mix mix{};
    if(id<0){
        Sound sound=id==-1?Sound::Title:Sound::Solo;
        mix.stems[unsigned(sound)-Effects]=.60f;
    }else{
        assert(id>0&&unsigned(id)<=player.plans);
        bool ambience=atoi(argv[5]);
        mix.score={unsigned(id),float(atof(argv[3])),float(atof(argv[4])),ambience?0.f:.65f,ambience?.55f:0.f};
    }
    while(frames){
        int16_t pcm[2*BufferFrames];
        unsigned count=frames>BufferFrames?BufferFrames:frames;
        player.render(mix,pcm,count);
        assert(!player.errors&&fwrite(pcm,4,count,stdout)==count);
        frames-=count;
    }
    player.close();
}
