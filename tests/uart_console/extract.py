"""Extract the production diagnostic call sites for mocked host execution."""

from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[2]
# Drop disabled comments so only executable diagnostic statements are tested.
# Each caller checks ownership independently before emitting a message.
writers = []
for name in ("network/events.cpp", "network/wifi.cpp"):
    source = (root / "src" / name).read_text()
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    lines = [line.split("//", 1)[0].strip() for line in source.splitlines()]
    for i, line in enumerate(lines):
        if re.match(r"(?:Serial\.|console->)println\(", line):
            code = [line]
            if lines[i - 1].startswith("if (") and "consoleStream()" in lines[i - 1]:
                code.insert(0, lines[i - 1])
            writers.append("\n".join(code))

assert len(writers) == 2, f"Unexpected diagnostic call sites: {len(writers)}"
Path(sys.argv[1]).write_text("void writeDiagnostics() {\n"
    + "\n".join("{\n" + writer + "\n}" for writer in writers) + "\n}\n")
