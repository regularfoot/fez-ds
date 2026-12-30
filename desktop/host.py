"""Build the native data packers without importing a game or an ARM toolchain.

Run from the root of a clean release tree with the pinned shared/ checkout
unpacked. LZ4_ROOT must provide include/lz4*.h and lib/liblz4.a.
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys

WIN = sys.platform == 'win32'
SRC = Path('shared/source')
BUILD = Path('build')
CAMP = BUILD / 'campaign'
PLAYER = BUILD / 'player.cpp'
LZ4 = Path(os.environ.get('LZ4_ROOT', '/opt/homebrew/opt/lz4')).resolve()
CXX = os.environ.get('CXX', 'g++' if WIN else 'c++')
TOOLS = ('house-pack', 'village-pack', 'music/player', 'campaign/export',
         'campaign/recorder', 'campaign/lens-walk', 'campaign/loading',
         'campaign/opening', 'campaign/cards', 'campaign/film')

# tools/player.py normally compiles this table into the host packers. Load
# the per-installation table as decimal data instead, never as executable code.
GRID = r'''
    struct ContactTable {
        unsigned offsets[LocationCount+1]{};
        std::vector<unsigned> entries;
        bool load() {
            std::ifstream in("build/wall_grid.inc");
            std::string line;
            if (!std::getline(in,line) || line!="static constexpr unsigned jointOffsets[] = {") return false;
            char sep;
            unsigned previous=0;
            for (auto& offset:offsets) {
                if (!(in>>offset>>sep) || sep!=',' || offset<previous || offset>(1u<<24)) return false;
                previous=offset;
            }
            if (offsets[0] || !previous || !(in>>line) || line!="};") return false;
            if (!std::getline(in>>std::ws,line) || line!="static constexpr unsigned joints[] = {") return false;
            entries.resize(previous);
            for (auto& joint:entries)
                if (!(in>>joint>>sep) || sep!=',') return false;
            return (in>>line) && line=="};" && (in>>std::ws).eof();
        }
    };
    static ContactTable table;
    static const bool ready=table.load();
    if (!ready) {
        fputs("Missing or invalid build/wall_grid.inc\n",stderr);
        return false;
    }
    const auto& jointOffsets=table.offsets;
    const auto* joints=table.entries.data();
'''


def prepare():
    if not (LZ4/'lib/liblz4.a').is_file():
        raise FileNotFoundError(LZ4/'lib/liblz4.a')
    (BUILD/'music').mkdir(parents=True, exist_ok=True)
    (CAMP/'reference').mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, PYTHONPATH='shared/tools', PYTHONUTF8='1')

    def generate(tool, *args):
        sp.run([sys.executable, '-B', f'tools/{tool}.py', *args], env=env, check=True)

    grid_loader = BUILD/'contact_loader.inc'
    grid_loader.write_text(GRID, encoding='ascii')
    generate('player', SRC/'room.cpp', grid_loader, PLAYER)
    PLAYER.write_text('#include <fstream>\n' + PLAYER.read_text(encoding='utf-8'), encoding='utf-8')
    generate('speaker_names', BUILD/'speaker_names.inc')
    generate('title_ds', SRC/'title_mesh.hpp', CAMP/'title_ds.hpp')
    generate('film_step', SRC/'finale.inc', CAMP/'film_step.inc')
    for f in ('adventure.cpp', 'blocks.inc'):
        shutil.copyfile(SRC/f, CAMP/'reference'/f)
    if WIN:
        # Keep the cartridge code untouched. Only the desktop recorder needs
        # these UCRT file semantics, and the mixer pipes raw PCM to Python.
        save = (SRC/'save.cpp').read_text(encoding='utf-8')
        save = save.replace('mkdir(directory,0777)', '_mkdir(directory)')
        save = save.replace('O_WRONLY|', 'O_WRONLY|O_BINARY|')
        (BUILD/'save.cpp').write_text('#include <direct.h>\n'+save, encoding='utf-8')
        recorder = Path('shared/tests/travel_test.cpp').read_text(encoding='utf-8')
        # The builder creates a new, private work directory for each run.
        # As in the original recorder, fail instead of reusing a test slot.
        recorder = recorder.replace('/tmp/fez-', 'build/fez-')
        for path in ('folder', 'directory'):
            recorder = recorder.replace(f'mkdtemp({path})!=nullptr', f'_mkdir({path})==0')
        (BUILD/'recorder.cpp').write_text('#include <direct.h>\n'+recorder, encoding='utf-8')
        # --walls exchanges raw masks both ways. The mixer sends PCM on stdout.
        (BUILD/'streams.cpp').write_text(r'''
#include <io.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
struct Pipes {
    Pipes() {
        if (_setmode(_fileno(stdout), _O_BINARY) < 0) abort();
        if (stdin && _fileno(stdin)>=0) _setmode(_fileno(stdin), _O_BINARY);
    }
} rawPipes;
''', encoding='ascii')


def compile_one(job):
    name, flags, sources, compress = job
    target = BUILD/(name + ('.exe' if WIN else ''))
    cmd = [CXX, '-std=c++17', '-Isrc/house', '-Ishared/source', *flags.split()]
    if WIN:
        cmd += ['-static', '-Wl,--stack,67108864', '-D_USE_MATH_DEFINES', '-include', 'cmath',
                '-ffile-prefix-map='+str(Path.cwd())+'=.']
    if compress:
        cmd += ['-I'+str(LZ4/'include')]
    if WIN and name in ('campaign/export', 'music/player'):
        cmd += [BUILD/'streams.cpp']
    cmd += sources
    if compress:
        cmd.append(LZ4/'lib/liblz4.a')
    if '-ffunction-sections' in cmd:
        cmd.append('-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections')
    print('Building', target, flush=True)
    sp.run([*cmd, '-o', target], check=True)


def main():
    prepare()

    def source(names):
        return [SRC/(n+'.cpp') for n in names.split()]

    replay = [PLAYER, *source('panel story game elders warp flow menu'),
              BUILD/'save.cpp' if WIN else SRC/'save.cpp',
              CAMP/'reference/adventure.cpp', SRC/'language.cpp']
    story = [PLAYER, *source('story game adventure panel')]
    campaign = [PLAYER, *source('story panel')]
    opening = source('room panel menu')
    cards = source('language story flow adventure room')
    if WIN:
        # The PE linker may resolve references before discarding unused code.
        # Supply all its definitions, leaving the original choice of room.cpp
        # (plain or patched) unchanged for each tool.
        story = campaign = replay
        opening = [SRC/'room.cpp', *replay[1:]]
        # lcd_text.hpp already includes panel.cpp and menu.cpp.
        cards = [p for p in opening if p.name not in ('panel.cpp', 'menu.cpp')]
    vi = '-Isrc/village '
    section = ' -ffunction-sections'
    paint = '-O3 -fno-strict-aliasing'+section
    route = '-O2 -ffp-contract=off'

    jobs = [
        ('campaign/recorder', route+' -Ishared/tests',
         ['build/recorder.cpp' if WIN else 'shared/tests/travel_test.cpp', *replay], False),
        ('campaign/lens-walk', route+' -Ishared/tests', ['tools/lens_walk.cpp', *replay], False),
        ('campaign/export', '-Isrc/campaign '+paint, ['tools/campaign.cpp', *campaign], True),
        ('village-pack', vi+'-Ibuild '+paint, ['tools/village.cpp', *story], True),
        ('campaign/cards', vi+'-O2'+section, ['tools/cards.cpp', *cards], True),
        ('campaign/opening', vi+'-Ibuild/campaign -O3'+section, ['tools/opening.cpp', *opening], False),
        ('campaign/film', vi+'-Ibuild/campaign -O3 -ffp-contract=off', ['tools/film.cpp'], True),
        ('campaign/loading', vi+'-O2', ['tools/loading.cpp'], False),
        ('house-pack', '-O2', ['tools/house.cpp', PLAYER], False),
        ('music/player', '-O3', ['tools/music.cpp', SRC/'mixer.cpp'], False),
    ]
    assert sorted(j[0] for j in jobs) == sorted(TOOLS)
    # The village packer includes projection.hpp but never draws the glows.
    # Declarations only: accidental use would produce a linker error. Refuse
    # to pick up any generated graphics from an existing cartridge build.
    tiles = BUILD/'light_tiles.inc'
    with tiles.open('x', encoding='ascii') as out:
        out.write('extern const uint16_t halo[1024], rainbow[1024];\n')
    try:
        with ThreadPoolExecutor(max_workers=min(4, os.cpu_count() or 1)) as workers:
            list(workers.map(compile_one, jobs))
    finally:
        tiles.unlink()


if __name__ == '__main__':
    main()
