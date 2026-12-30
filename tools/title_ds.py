"""Adapt the donor's vector title without changing the shared 3DS checkout."""
from pathlib import Path
import sys


def adapt(text):
    # The platform badge consists of three filled panels followed later
    # by their edges. Both must go, even in the pulse and travel frames.
    def cut(source, begin, end):
        if source.count(begin) != 1 or source.count(end) != 1:
            raise ValueError(f'Check the title mesh near {begin!r}')
        start = source.index(begin)
        return source[:start] + source[source.index(end, start):]
    text = cut(text, '    static Vec3 cube(', '    void lettering()')
    text = cut(text, '        for (unsigned side=0;side<3;++side)\n            face(cube(', '        fill=count;')
    text = cut(text, '        for (int face=0;face<3;++face) {', '        wireEnd=count;')
    if 'cube(' in text or 'brand::' in text or '        stars(' not in text:
        raise ValueError('Unexpected platform mark in title mesh')
    return text


if __name__ == '__main__':
    source, target = map(Path, sys.argv[1:])
    target.write_text(adapt(source.read_text()))

