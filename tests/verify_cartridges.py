"""Read the two built cartridges as a DS would. No card or save access."""
import argparse
from hashlib import sha256
from pathlib import Path
from struct import iter_unpack, pack, unpack_from


# Same order as CART_DATA, DROM and the index written by tools/cartridge.py.
OLD_BANKS = ('village.pack', 'tower.pack', 'effects.bin', 'game.bin',
         'places.bin', 'opening.bin', 'music.bin')
START_BANKS = OLD_BANKS + ('world.pack',)
BANKS = START_BANKS + ('turns.bin',)
DIRECTORY = 1792 * 8  # cards::Count * sizeof(cards::Image)


def check_places(fd, start, size, require_new=False):
    magic, original, extra, end = unpack_from('<4sIII', read_at(fd, start, 16))
    if magic == b'FDC5' and not require_new:
        return
    assert magic == b'DSP1' and end == size and 0 < original < 0x40000000
    pages = (original + 4095) // 4096
    cursor = (512 + 4*pages + 511) & ~511
    assert cursor < extra < size and extra%512 == 0
    data = read_at(fd, start + 512, pages*4)
    remaining = 0
    for desc, in iter_unpack('<I', data):
        if desc & 0x80000000:
            assert (desc & 0x7ffffe00) == cursor
            assert remaining <= (desc & 511) + 1
            remaining = desc & 511
            cursor += 4096
        else:
            assert not remaining
            count = desc & 4095
            assert 0 < count <= 3584 and (desc >> 12)*512 == cursor
            cursor += (count + 511) & ~511
    assert not remaining and cursor == extra
    directory = read_at(fd, start + extra, 156*512)
    cursor += len(directory)
    total = 0
    for level in range(156):
        pos = level * 512
        enabled, = unpack_from('<I', directory, pos+144)
        assert enabled in (0, 1)
        if not enabled:
            assert not any(directory[pos:pos+512])
            continue
        base = None
        for offset, count, n in iter_unpack('<III', directory[pos:pos+144]):
            assert n%512 == 0 and count*12 <= n
            local = 0x40000000 + cursor - extra - offset
            assert 0 <= local < original and local%512 == 0
            assert base is None or base == local
            base = local
            cursor += n
            total += 1
    assert total == 1716 and cursor == end
    print(f'DSP1 {original} original bytes, {pages} pages, {total} angled views checked')


def crc16(data):
    value = 0xffff
    for byte in data:
        value ^= byte
        for _ in range(8):
            value = (value >> 1) ^ (0xa001 if value & 1 else 0)
    return value


def read_at(fd, start, size):
    fd.seek(start)
    data = fd.read(size)
    if len(data) != size:
        raise ValueError(f'Truncated data at {start}')
    return data


def digest(fd, start, size):
    checksum = sha256()
    fd.seek(start)
    while size:
        chunk = fd.read(min(size, 1 << 20))
        if not chunk:
            raise ValueError(f'Unexpected EOF in {fd.name}')
        checksum.update(chunk)
        size -= len(chunk)
    return checksum.hexdigest()


def locale_directory(fd, end, size, legacy=False, menu_rows=None):
    """Check all directories, shared streams, cues, story and alignment."""
    header = read_at(fd, end-512, 512)
    magic, length, primary, mask = unpack_from('<4sIII', header)
    if magic != b'FLC1':
        return None
    directory = 2048*8
    assert 512 < length < size and length % 512 == 0
    assert primary < 10 and 0 < mask < 1024 and mask >> primary & 1
    data = read_at(fd, end-length, length)
    tags = ('en', 'ru', 'fr', 'it', 'de', 'es', 'pt', 'ja', 'ko', 'zh')
    bounds = {(length-512, length)}
    regions = {}
    groups = {}
    seen = set()
    for lang, tag in enumerate(tags):
        ix, script, name, pages, letters, strips = unpack_from('<II2sHHH', header, 16+16*lang)
        if not (mask >> lang & 1):
            assert not any(header[16+16*lang:32+16*lang])
            continue
        assert name == tag.encode() and 0 < pages <= 384
        assert 0 < letters < 160 and 0 < strips <= 256
        assert ix % 512 == script % 512 == 0 and directory+512 <= ix < script <= length
        base = length-script
        bounds.add((length-ix, length-ix+directory))
        stop = base+2048+((pages*444+511) & ~511)
        assert stop <= length-ix
        bounds.add((base, stop))
        ids = unpack_from(f'<{pages}H', data, base)
        assert ids[0] == 0 and all(b-a in (0, 1) for a,b in zip(ids,ids[1:]))
        delays = unpack_from(f'<{pages}H', data, base+768)
        assert min(delays) > 0
        text = unpack_from('<160H',data,base+1536)
        assert text.index(0)==letters
        for i,event in enumerate(ids):
            group, focus, lines = unpack_from('<III', data, base+2048+444*i)
            assert group and groups.setdefault(event, group) == group and 1 <= lines <= 4
        seen.add(ids[-1])
        offsets = set()
        lines = {}
        sizes = {}
        records = {}
        for i,(back,w,h,sectors) in enumerate(iter_unpack('<IHBB', data[length-ix:length-ix+directory])):
            if not w:
                assert not back and not h and not sectors
                continue
            assert 0 < w <= 256 and 0 < h <= 192
            assert ix < back <= length and back % 512 == 0
            offsets.add(i)
            sizes[i] = w, h
            records[i] = back, w, h, sectors
            encoded = 512*sectors if sectors else (2*w*h+511) & ~511
            pos = length-back
            limit = pos+encoded
            assert limit <= length-ix
            bounds.add((pos,limit))
            if menu_rows is not None and 1677 <= i < 1695:
                lines[i] = (w, h, sha256(data[pos:limit]).digest())
            if sectors:
                assert i not in (1225,1228)
                for at in range(0,w*h,2048):
                    n, = unpack_from('<H',data,pos)
                    assert 0 < n <= 2*min(w*h-at,2048)
                    pos += n+2
                assert 0 <= limit-pos < 512 and not any(data[pos:limit])
        assert all(start+j in offsets for start in (200,584) for j in range(pages))
        assert set(range(1224,1230)) <= offsets
        if not legacy or 30 in offsets:
            assert sizes.get(30) == (256,96), "save notice must use the native DS grid"
        if 9 in offsets or 1232 in offsets:
            # The previous directory left an unused interval after mail.
            # The DS preview and selected-room texture have distinct sizes.
            assert sizes[8] == (256,20) and sizes[9] == (20,12)
            assert sizes[27] == (256,138) and sizes[28] == (256,12) and sizes[29] == (10,60)
            assert all(sizes[32+i] == (64,64) for i in range(138))
            assert offsets.intersection(range(1230,1384)) == set(range(1232,1370)) | {1383}
            assert all(sizes[1232+i] == (42,42) for i in range(138)) and sizes[1383] == (42,42)
            assert offsets.intersection(range(180,200)) == set(range(182,193))
            previews = {records[i] for i in range(1232,1370)}
            assert all(records[i] in previews for i in range(182,193))
        else:
            assert not offsets.intersection(range(1230,1384))
        assert set(range(1430,1672)) <= offsets and set(range(1792,1792+strips)) <= offsets
        if menu_rows is not None:
            menu_rows[tag] = lines
        regions[tag]=offsets
    parts=sorted(bounds)
    assert parts[0][0]==0 and all(a[1]==b[0] for a,b in zip(parts,parts[1:]))
    assert len(seen)==1
    print(f"Language bank {length} bytes, {len(parts)} ranges, {len(groups)} events, {', '.join(regions)}")
    return regions[tags[primary]], size-length


def inspect(path, code, loading=None, world=None, turns=False, legacy=False, menu_rows=None):
    with path.open('rb') as fd:
        n = path.stat().st_size
        h = read_at(fd, 0, 512)
        assert h[12:16] == code
        assert h[18] == 2 or (legacy and code == b'FZDC' and h[18] == 0)
        if h[18] == 2:
            assert unpack_from('<3I', h, 0x20) == (0x4000, 0x02000800, 0x02000000)
            assert unpack_from('<2I', h, 0x34) == (0x03800000, 0x03800000)
        assert n % 512 == 0 and n <= 131072 << h[20]
        assert unpack_from('<HH', h, 0x15c) == (crc16(h[0xc0:0x15c]), crc16(h[:0x15e]))
        used, = unpack_from('<I', h, 0x80)
        assert used <= n
        names, length, fat, size = unpack_from('<4I', h, 0x40)
        formats = {len(row) * 8: row for row in (OLD_BANKS, START_BANKS, BANKS)}
        assert 8 <= length <= 512 and size in formats
        banks = formats[size]
        if world or loading:
            assert "world.pack" in banks, "Cold loading requires the world bank"
        tree = read_at(fd, names, length)
        pos, first, dirs = unpack_from('<IHH', tree)
        assert (first, dirs) == (0, 1)
        files = {}
        last = fat + size
        for a, b in iter_unpack('<II', read_at(fd, fat, size)):
            count = tree[pos]
            assert 0 < count < 128 and pos + 1 + count <= length
            key = tree[pos + 1:pos + count + 1].decode('ascii')
            pos += count + 1
            assert key not in files and a >= last and a % 512 == 0 and a < b <= used
            files[key] = (a, b - a)
            last = b
        assert tree[pos] == 0 and set(files) == set(banks)
        # Match the ARM9 handoff in bridge.hpp, even for an old image.
        assert 0 < files['game.bin'][1] <= 512 * 1024, 'Campaign exceeds the launcher limit'

        # The launcher uses a direct table. The other tests independently
        # locate the world and effect banks by examining the NitroFS FAT.
        table = b''.join(pack('<II', *files[key]) for key in banks)
        start, _, _, length = unpack_from('<4I', h, 0x20)
        assert start + length <= names
        image = read_at(fd, start, length)
        assert image.count(table) == 1
        if not legacy and h[18] == 2:
            # TWiLight Menu++ iconTitle.cpp + perGameSettings.cpp.
            # The ARM7 supplied here owns the SD controller directly.
            entry = unpack_from('<I', h, 0x24)[0] - 0x02000000
            assert unpack_from('<4I', image, entry) == (0xe3a00301,0xe5800208,0xe3a00013,0xe129f000)
            a7, _, base7, len7 = unpack_from('<4I', h, 0x30)
            arm7 = read_at(fd, a7, len7)
            probe, = unpack_from('<I', arm7, 0xc8)
            if 0x037f0000 <= probe < 0x03810000:
                offset = ((probe+3)&~3) - base7 + 0x200
                assert offset >= 0 and pack('<I',0x04004800) in arm7[offset:offset+0x800]
            print(f'{code.decode()} native SD homebrew entry and ARM7 detection OK')
        if 'world.pack' in files:
            assert length <= 512*1024 and files['world.pack'][1] > length
            assert length % 512 == 0
            print(f'ARM9 {length} bytes before loading, world {files["world.pack"][1]} bytes')
        if turns:
            assert 'turns.bin' in files
        check_places(fd, *files['places.bin'], require_new=turns)
        if 'turns.bin' in files:
            first, count = files['turns.bin']
            book = read_at(fd, first, 2048)
            assert book[:4] == b'ARC2'
            for start_curve, frames, end in [(4,27,10), (31,27,6), (58,40,12)]:
                poses = book[start_curve:start_curve + frames]
                assert list(poses) == sorted(poses) and set(poses) == set(range(end+1))
            records = unpack_from('<429H', book, 98)
            assert records[0] == 4 and records[-1] * 512 == count
            for low, high in zip(records, records[1:]):
                assert 1024 <= (high - low) * 512 <= 144*1024 - 50872
        if loading:
            # The final part of ARM9 initializes Stage. A missing SD card
            # must leave the entire diagnostic font readable.
            plain = loading.read_bytes()
            assert image.endswith(plain + bytes(-len(plain) % 512))
            if plain[:4] == b'FNT1':
                glyphs, = unpack_from('<I', plain, 4)
                assert 0 < glyphs <= 2048 and len(plain) == 8+glyphs*80
                assert plain[8:] in read_at(fd, *files['world.pack'])
                codes = [unpack_from('<H', plain, 8+i*80)[0] for i in range(glyphs)]
                assert codes == sorted(set(codes))
                assert set(map(ord, 'FEZ-DSI.N012 ОШИБКА ЧТЕНИЯ')) <= set(codes)
            else:
                # Earlier builds also carry the loading picture.
                pixels = unpack_from('<49152H', plain)
                assert all(p & 32768 for p in pixels)
                assert len(set(pixels)) > 200
                assert plain[98304+77] in (128,154)
                glyphs, = unpack_from('<H', plain, 98304+78)
                assert glyphs and len(plain) == 98304+80+glyphs*80

        # The opening directory uses reverse offsets measured from EOF.
        start, length = files['opening.bin']
        end = start + length
        current = locale_directory(fd,end,length,legacy,menu_rows)
        if current:
            offsets, film_size = current
        else:
            cards = read_at(fd, end - DIRECTORY, DIRECTORY)
            offsets = set()
            bounds = []
            for i, (back, width, height) in enumerate(iter_unpack('<IHH', cards)):
                if not width:
                    assert not back and not height
                    continue
                assert 0 < width <= 256 and 0 < height <= 192
                assert DIRECTORY < back <= length and back % 512 == 0
                offsets.add(i)
                bounds.append((end - back, end - back + ((2 * width * height + 511) & ~511)))
            bounds.sort()
            assert all(a[1] == b[0] for a, b in zip(bounds, bounds[1:]))
            assert bounds[-1][1] == end - DIRECTORY
            film_size = bounds[0][0] - start
        if current and 9 in offsets:
            # Both images support TWL SD. Only the DSi image may
            # have the FZDI marker that admits the extended ROM cache.
            arm9i, _, high, extra = unpack_from('<4I',h,0x1c0)
            if h[18] == 2:
                assert high == 0x02400000 and extra == 512
                assert last <= arm9i <= n-extra and read_at(fd,arm9i,4) == code
                arm7i, _, shared, more = unpack_from('<4I',h,0x1d0)
                assert shared == 0x02e80000 and more == 512
                assert arm9i+extra <= arm7i <= n-more and read_at(fd,arm7i,4) == code
            else:
                assert arm9i == high == extra == 0
        sums = {name: digest(fd, *files[name]) for name in banks}
        if world:
            assert sums['world.pack'] == sha256(world.read_bytes()).hexdigest()
        sums['opening before cards'] = digest(fd, start, film_size)
        print(f'{path} bytes={n} header=OK NitroFS=OK launcher=OK '
              f'cards={len(offsets)} splash_and_film={film_size}')
        for name, result in sums.items():
            print(f'{name} {result}')
        return sums, offsets


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ds', type=Path)
    parser.add_argument('dsi', type=Path)
    parser.add_argument('--baseline', type=Path, help='Earlier DS image with the same opening sequence')
    parser.add_argument('--tower', type=Path, help='Independent tower.pack rebuilt with the new optical geometry')
    parser.add_argument('--loading', type=Path, help='Resident ARM9 diagnostic font or legacy loading image')
    parser.add_argument('--world', type=Path, help='First scene read by the launcher')
    parser.add_argument('--turns', action='store_true', help='Require both sets of intermediate camera views')
    args = parser.parse_args()
    menu, previous = {}, {}
    left, cards = inspect(args.ds, b'FZDC', args.loading, args.world, args.turns, menu_rows=menu)
    right, cards_i = inspect(args.dsi, b'FZDI', args.loading, args.world, args.turns)
    assert cards == cards_i and (len(cards) == 988 or 1792 in cards)
    assert left.keys() == right.keys()
    assert {key for key in left if left[key] != right[key]} == {'game.bin'}
    print(f'All {len(left)-2} shared data banks match. Each target has its own game executable.')
    if args.tower:
        assert left['tower.pack'] == sha256(args.tower.read_bytes()).hexdigest(), args.tower
        print('The optical tower bank matches the independently rebuilt tower.pack.')
    if args.baseline:
        old, prior = inspect(args.baseline, b'FZDC', legacy=True, menu_rows=previous)
        if prior - cards == set(range(1689,1695)):
            # Five scale states became two. Both highlight states are
            # stored separately. All four following options have moved.
            assert cards < prior and menu and menu.keys() == previous.keys()
            for tag, rows in menu.items():
                before = previous[tag]
                assert set(before) == set(range(1677,1695))
                assert set(rows) == set(range(1677,1689))
                assert all(row[:2] == (256,21) for row in rows.values())
                assert len({rows[i] for i in range(1677,1681)}) == 4
                assert all(rows[i] == before[i+6] for i in range(1681,1689))
            print(f'Two scales and unchanged remaining settings in {len(menu)} languages.')
        else:
            assert (prior - cards) <= set(range(1230,1384))
        additions = {8,9,27,28,29,1383} | set(range(182,193)) | set(range(1232,1370))
        assert (cards - prior) <= set(range(1672,2048)) | additions
        for key in ('village.pack', 'music.bin', 'opening before cards'):
            assert left[key] == old[key], key
        if not args.tower:
            assert left['tower.pack'] == old['tower.pack'], 'tower.pack'
            print('The tower bank matches the previous cartridge.')
        print('Baseline matches for the village, music and both opening film banks.')
        print('The six letter cards and the remaining menu states are intact.')


if __name__ == '__main__':
    main()

