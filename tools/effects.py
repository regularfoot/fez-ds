"""Pack only local FEZ sound effects. Hardware IMA has one header per sound."""
from array import array
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import struct
import sys
from audio import convert
from fez_content import Content, check, take, u32
from support import schema

STEP = (7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,
        80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,
        494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,
        2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,
        8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,
        27086,29794,32767)


def encode(samples):
    predicted, index = samples[0], 0
    data = bytearray(struct.pack("<hH", predicted, index))
    for j in range(1, len(samples)):
        step = STEP[index]
        diff = samples[j] - predicted
        bits = 8 if diff < 0 else 0
        delta, error = step >> 3, abs(diff)
        for mask in (4, 2, 1):
            if error >= step:
                error -= step
                delta += step
                bits |= mask
            step >>= 1
        predicted = max(-32767, min(32767, predicted + (-delta if bits & 8 else delta)))
        index = max(0, min(88, index + (-1,-1,-1,-1,2,4,6,8)[bits & 7]))
        if j & 1:
            data.append(bits)
        else:
            data[-1] |= bits << 4
    return data + bytes(-len(data) % 4)


def build(source, dest, extra=None):
    content = Content(source)
    keys = dict(re.findall(r'^(?:SFX|BGM)\((\w+), "@?([^"]+)"', schema("sounds.inc"), re.M))
    effects = re.findall(r"^FX\((\w+),(\d+),(\d+)\)", Path("src/village/effects.inc").read_text(), re.M)

    if extra:
        campaign = re.findall(r"^FX\((\w+),(\d+),(\d+)\)", Path(extra).read_text(), re.M)
        sfx = set(re.findall(r"^SFX\((\w+),", schema("sounds.inc"), re.M))
        # The source streams these long sound effects through the track
        # mixer. Only accept the named, one-shot ending cues in effects.inc.
        sfx.update(re.findall(r'^BGM\((\w+), "@ending/(?:pyramid|hexrebuild|cutscene64)/', schema("sounds.inc"), re.M))
        check(all(name in sfx for name, _, _ in campaign), "unknown campaign sound effect")
        effects.extend(campaign)
        # Keep the original cue numbers. The DS mixer selects these extra
        # material variants only for the full cartridge.
        steps = re.findall(r'^STEP\((\w+),"(gomez/footsteps/(?:grass|wood|stone)/step0[1-6])",(\d+),(\d+)\)',
                           Path("src/village/step_samples.inc").read_text(), re.M)
        for name, key, gain, limit in steps:
            check(name not in keys, "duplicate step id")
            keys[name] = key
            effects.append((name, gain, limit))
        hits = [keys[n] for n, _, _ in effects if re.fullmatch(r"gomez/footsteps/\w+/step\d+", keys[n])]
        check(len(hits) == len(set(hits)) == 24 and all(
            f"gomez/footsteps/{surface}/step{i:02}" in hits
            for surface in ("grass", "metal", "wood", "stone") for i in range(1, 7)),
            "expected six distinct hits per material")
    check(len({name for name, _, _ in effects}) == len(effects), "duplicate sound effect")

    def convert_one(entry):
        name, gain, limit = entry
        f = content.open("sounds/" + keys[name])
        f.tag("SoundEffect")
        fmt, channels, hz, _, _, bits = struct.unpack("<HHIIHH", take(f, u32(f))[:16])
        check(fmt == 1 and bits == 16 and channels in (1, 2), name)
        pcm = take(f, u32(f))
        rate = 9600 if int(limit) > 1800 else 16000
        frames = rate * int(limit) // 1000
        args = ["-f","s16le","-ar",str(hz),"-ac",str(channels),"--",
                "-ar",str(rate),"-ac","1","-f","s16le"]
        samples = array("h", convert(args, pcm))
        if sys.byteorder != "little":
            samples.byteswap()
        start = next((i for i, x in enumerate(samples) if abs(x) > 24), 0)
        start = max(0, start - rate//150)
        samples = samples[start:start+frames]
        peak = max(map(abs, samples))
        check(peak > 0, name)
        ramp = min(rate // 14, len(samples))
        scale = 27500 / peak
        for i, sample in enumerate(samples):
            samples[i] = round(sample * scale * min(1, (len(samples)-1-i)/ramp))
        blob = encode(samples)
        check(4 < len(blob) <= 15360, name)
        return blob, rate, int(gain)

    data = bytearray((len(effects)*12+511) & ~511)
    check(len(effects)*12 <= len(data), "sound index overflow")
    with ThreadPoolExecutor(4) as pool:
        for i, (blob, rate, gain) in enumerate(pool.map(convert_one, effects)):
            struct.pack_into("<IIHH", data, i*12, len(data), len(blob)//4, round(16756991/rate), gain)
            data.extend(blob)
            data.extend(bytes(-len(data) % 512))
    Path(dest).write_bytes(data)
    print(len(effects), "FEZ effects,", len(data), "bytes")


if __name__ == "__main__":
    build(*sys.argv[1:])
