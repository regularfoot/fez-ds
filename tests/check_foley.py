"""Run 3DS movement and contact probes against DS effect dispatch and a read-only NDS.

Reuse the donor assertions about which events occur. The DS has no 3DS
stream mixer, so this probe does not cover PCM output or continuous wind.
"""
import argparse
import os
import re
import struct
from pathlib import Path
import subprocess
import tempfile


def bridge(port, work):
    s = (port / 'tests/foley_test.cpp').read_text()
    s = s[s.index('void reset() {'):s.index('void liquids() {')]
    # The fixture calls the hardware path instead of Listener::update.
    # Preserve the volume threshold, hit counts and quiet settled-box checks.
    i = s.index('                for (unsigned j=0;j<msg.count;')
    j = s.index('                for (int j=0;j<8;++j)', i)
    s = s[:i] + s[j:]
    s = s.replace('Mix msg=listen();', 'listen();')
    # Inspect the period only for these three seeded contacts. Other
    # pickups in the test can make unrelated impacts later.
    s = s.replace('for (float speed:', 'unsigned prior=65536; for (float speed:')
    s = s.replace('auto hits=count(S::FloorHit);', 'auto hits=count(S::FloorHit); lastImpact=0;')
    s = s.replace('assert(', 'CHECK(')
    at = s.index('                for (int j=0;j<8;++j) { g.moveBlock')
    s = s[:at] + """                if(speed< -1){
                    assert(lastImpact>prior);
                    prior=lastImpact;
                    ++verifiedImpacts;
                }else assert(!lastImpact);
""" + s[at:]
    (work / 'ds_checks.inc').write_text(s)


def check_bank(rom):
    # Read the NitroFS table in exactly the image under test. Locate the
    # effects directory by its sector-aligned offsets and per-clip gains.
    clips = []
    for unit in ('village', 'campaign'):
        data = Path(f'src/{unit}/effects.inc').read_text()
        clips.extend(re.findall(r'^FX\((\w+),(\d+),(\d+)\)', data, re.M))
    extra = Path('src/village/step_samples.inc').read_text()
    steps = re.findall(r'^STEP\((\w+),"([^"]+)",(\d+),(\d+)\)', extra, re.M)
    assert len(steps) == len({s[1] for s in steps}) == 9
    clips.extend((name, gain, ms) for name, _, gain, ms in steps)
    directory = (len(clips) * 12 + 511) & ~511
    assert len({c[0] for c in clips}) == len(clips)
    with rom.open('rb') as f:
        f.seek(0x48)
        start, length = struct.unpack('<II', f.read(8))
        if length > 65536 or length % 8:
            raise ValueError('Bad NitroFS table')
        f.seek(start)
        matches = []
        for begin, end in struct.iter_unpack('<II', f.read(length)):
            if end - begin < directory:
                continue
            f.seek(begin)
            if struct.unpack('<I', f.read(4))[0] != directory:
                continue
            f.seek(begin)
            offsets = list(struct.iter_unpack('<IIHH', f.read(len(clips)*12)))
            recordings = set()
            pos = directory
            for (name, gain, ms), (offset, words, period, amount) in zip(clips, offsets):
                rate = 9600 if int(ms) > 1800 else 16000
                if (pos != offset or not 1 < words <= 3840 or period != round(16756991 / rate)
                        or amount != int(gain) or begin + pos + 4*words > end):
                    break
                f.seek(begin + pos)
                sample = f.read(4*words)
                if len(sample) != 4*words or not any(sample[4:]):
                    raise ValueError(f'Truncated or empty effect {name}')
                if re.fullmatch(r'(?:Grass|Wood|Stone|Metal)(?:Step0)?[1-6]', name):
                    recordings.add(sample)
                pos += (4*words+511) & ~511
            else:
                if pos == end-begin:
                    if len(recordings) != 24:
                        raise ValueError(f'Expected 24 distinct surface recordings in {rom}')
                    matches.append(pos)
    if len(matches) != 1:
        raise ValueError(f'No unique matching DS sound bank in {rom}')
    print(f'Effect bank {len(clips)} clips in {matches[0]} bytes checked', flush=True)



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom', type=Path, nargs='+')
    parser.add_argument('--port', type=Path, default=Path('build/fixes-3ds/ref'))
    parser.add_argument('--engine', type=Path, default=Path('build/fixes-3ds/engine'))
    parser.add_argument('--tapes', type=Path, help='beyond.bin, ending64.bin and synthetic plus-start.bin')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='ds-foley-') as name:
        work = Path(name)
        bridge(args.port, work)
        binary = work / 'events'
        units = 'room game story adventure warp elders state'.split()
        includes = [work, Path('src/house'), args.engine, Path('src/campaign'), Path('src/village'),
                    args.port/'source', args.port/'tests', Path('tests')]
        cxx = [os.environ.get('CXX', 'c++'), '-std=c++17', '-O2', '-ffp-contract=off',
                        '-fno-strict-aliasing', *('-I'+str(p) for p in includes),
               ]
        engine = [args.engine / (u+'.cpp') for u in units]
        subprocess.run([*cxx, 'tests/foley_ds.cpp', *engine, '-o', binary], check=True)
        if args.tapes:
            # Compile the reference listener against the DS room loader.
            # Copy only its event queue implementation from the mixer.
            source = args.port / 'source'
            m = (source / 'mixer.cpp').read_text()
            cue = m[m.index('void Mix::cue('):m.index('void Mixer::play(')]
            (work / 'donor_listener.inc').write_text((source / 'foley.cpp').read_text() +
                        '\nnamespace fez::audio {\n' + cue + '\n}\n')
            trace = work / 'compare'
            subprocess.run([*cxx, 'tests/contact_tape.cpp', *engine, '-o', trace], check=True)
        status = 0
        for rom in args.rom:
            print(rom, flush=True)
            check_bank(rom)
            status |= subprocess.run([binary, rom]).returncode != 0
            if args.tapes:
                for name in ('beyond', 'ending64'):
                    print(name, flush=True)
                    cmd = [trace, rom, args.tapes / (name+'.bin')]
                    if name == 'ending64':
                        cmd.append(args.tapes / 'plus-start.bin')
                    status |= subprocess.run(cmd).returncode != 0
        return status


if __name__ == '__main__':
    raise SystemExit(main())
