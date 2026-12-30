"""Use the shared language bank's names in the base village dialogue."""
import json
from pathlib import Path
import sys
from languages import actors

names = ['{u%s,u%s},' % (json.dumps(k), json.dumps(v)) for k, v in actors.items()]
Path(sys.argv[1]).write_text("\n".join(names) + "\n", encoding="ascii")
