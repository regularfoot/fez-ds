"""Convert local game playback to mono IMA sectors. No downloads or synthesis."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import math
import re
import struct
import sys
import subprocess
from levels import NAMES
from support import schema, program
from audio import ima, convert, RATE
from score import AMBIENT, ABOVE, BELOW, MUTE

# The directory stays resident across scene loads. Track zero is silence.
DIRECTORY, RULES, BLOCK = 8192, 320, 512
SAMPLES = 1017
FORMAT = b"FZM1"


def build(player, source, output):
    with open(source, "rb") as f:
        magic, hz, effects, fixed, count, plans, length = struct.unpack("<4s6I", f.read(28))
        assert magic == b"FZA3" and hz == RATE and plans == 2*len(NAMES)+2
        samples = [struct.unpack("<IIIf", f.read(16)) for i in range(count)]
        start = f.tell()
        bank = []
        for i in range(plans):
            h = struct.unpack("<6H24s9H", f.read(54))
            bank.append((h, [struct.unpack("<7HBB2f", f.read(24)) for j in range(h[3])]))
        assert f.tell() == start+length

    # Collapse equivalent plans across rooms. Keep the four original time
    # phases, vertical zones, first visits and room-specific mute settings.
    tracks, ids, directory = [], {}, bytearray(DIRECTORY)
    names = re.findall(r"^(?:BGM|SFX)\((\w+)", schema("sounds.inc"), re.M)
    assert len(names) == fixed and plans+2 <= RULES

    def track(key, plan, hour, y, ambient, duration, group, once):
        if key not in ids:
            ids[key] = len(tracks)+1
            tracks.append((plan, hour, y, ambient, duration, group, once))
        return ids[key]

    for index, (h, parts) in enumerate(bank):
        song, tempo, meter = h[:3]
        bar = 60*meter/tempo
        end = index//2 >= len(NAMES) or NAMES[index//2].startswith("VILLAGEVILLE_3D_END")
        audible = [p for p in parts if not p[8]&MUTE]
        music = [p for p in audible if not p[8]&AMBIENT]
        zones = sorted({p[9] for p in (music or audible) if p[8]&(BELOW|ABOVE)})
        assert len(zones) <= 3
        zones += [30000.]*(3-len(zones))
        start = 16+index*16
        for n, y in enumerate([-1000., *zones]):
            for k, hour in enumerate((3, 12, 19, 23)):
                def active(p):
                    return (p[7] & (1 << k) and (not p[8]&BELOW or y < p[9])
                            and (not p[8]&ABOVE or y >= p[9]))
                parts_here = [p for p in music if active(p)]
                ambient = not parts_here
                if ambient:
                    parts_here = [p for p in audible if p[8]&AMBIENT and active(p)]
                if not parts_here:
                    continue
                sounds = tuple(p[0] for p in parts_here)
                if ambient:
                    # In rooms without music play the original environmental bed.
                    duration = max(samples[i][1] for i in sounds)/RATE
                    group = 0
                else:
                    # Preserve the source player's bar grid and delayed entrances.
                    longest = max(p[2]*bar+samples[p[0]][1]/RATE for p in music)
                    duration = longest if end else math.ceil(max(120.,longest)/bar)*bar
                    group = song
                directory[start+4*n+k] = track((group,sounds), index+1, hour, y,
                                                ambient, duration, group, end)
        # One byte per integral elevation threshold. Only three scenes use
        # more than one height band. Rules and thresholds have separate pages.
        assert all(z==30000 or 0 <= z < 255 for z in zones)
        for j,z in enumerate(zones):
            directory[16+RULES*16+index*3+j] = min(255,round(z))
    for number, name in enumerate(("Title","Solo"),1):
        seconds = samples[names.index(name)][1]/RATE
        directory[8+number] = track(name,-number,12,0,False,seconds,0,number==2)
    assert len(tracks)<256
    table = 16+19*RULES
    assert table+8*(len(tracks)+1) <= DIRECTORY
    struct.pack_into("<4sHH",directory,0,FORMAT,plans,len(tracks))
    print(len(tracks),"streams,",round(sum(t[4] for t in tracks)/60,1),"minutes",flush=True)

    def render(args):
        plan,hour,y,ambient,seconds,group,once = args
        frames = math.ceil(seconds*RATE)
        audio = subprocess.run([player,source,str(plan),str(hour),str(y),str(int(ambient)),str(frames)],
                               stdout=subprocess.PIPE,check=True).stdout
        assert len(audio)==4*frames
        # Smooth the wrap to the beginning of each recorded cycle.
        filters = f"afade=t=out:st={max(0.,seconds-.20)}:d=0.20"
        mono = convert(["-f","s16le","-ar",str(RATE),"-ac","2","--","-af",filters,
                        "-ac","1","-f","s16le"],audio)
        blob = ima(mono,1)
        assert len(blob)%BLOCK==0 and len(blob)//BLOCK < 65536
        return blob
    with open(output, "wb") as out, ThreadPoolExecutor(4) as pool:
        out.seek(DIRECTORY)
        for i,blob in enumerate(pool.map(render,tracks),1):
            plan,hour,y,ambient,seconds,group,once = tracks[i-1]
            struct.pack_into("<IHBB",directory,table+i*8,out.tell(),len(blob)//BLOCK,
                             group,int(once)|2*int(ambient))
            out.write(blob)
            print(i,plan,hour,y,"ambience" if ambient else "music",len(blob)//512,flush=True)
        print(out.tell(), "bytes")
        assert out.tell() < 285*1024*1024
        out.seek(0)
        out.write(directory)


if __name__ == "__main__":
    build(*sys.argv[1:])
