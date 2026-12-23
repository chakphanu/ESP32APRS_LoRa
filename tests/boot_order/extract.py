"""Take the end of setup(), from the last steps before the tasks start."""

from pathlib import Path
import sys

source = Path("../../src/main.cpp").read_text()
tail = source.split("    AFSKInitAct = false;\n    sendGnssBootCommand();\n", 1)[1]
tail = tail.split("\n}\n", 1)[0]
assert "startBootTasks();" in tail and "setEncoderPage" in tail

Path(sys.argv[1]).write_text(f"void endOfSetup()\n{{\n{tail}\n}}\n")
