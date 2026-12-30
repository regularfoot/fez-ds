"""Build the village's copy of the exact campaign spline without linking Game."""
from pathlib import Path
import sys

source, scene, output = map(Path, sys.argv[1:])
text = source.read_text()
first = text.index("void ShardFlight::sample(")
last = text.index("Vec3 Game::floatingItem(", first)
output.write_text('#include "room.hpp"\nnamespace fez {\n'+text[first:last]+'}\n')
# The launcher runs without Game, but uses the same ray generator.
story = scene.read_text()
start = story.index("void DotLight::step(")
with output.open('a') as dst:
    dst.write('namespace fez {\n' + story[start:story.index('\n}', start)+2] + '\n}\n')
