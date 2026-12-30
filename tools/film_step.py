"""Use the donor's clock and motion equations between the two playable locations."""
from pathlib import Path
import sys

source = Path(sys.argv[1]).read_text()
start = source.index('case F::GridWait:')
zoom = source.index('case F::CubeZoom:', start)
stop = source.index('if (t>12)', zoom)
Path(sys.argv[2]).write_text(source[start:stop] + 'if (t>12) e.cut(F::DrumZoom); break;\n')
# Follow the other branch from the blue hold to the final CRT shutdown.
second = source[source.index('case F::Space:'):source.index('if (t>6.5f) flow.finish')]
with Path(sys.argv[2]).open('a') as dst:
    dst.write(second + 'if (t>6.5f) e.cut(F::Wait); break;\n')
