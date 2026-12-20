"""Stage only the declarations and scheduler/defaults blocks needed by the fixture."""
from pathlib import Path
import sys

root, build = map(Path, sys.argv[1:])

def block(path, start, end):
    source = (root / path).read_text()
    assert source.count(start) == 1, (path, start)
    before, content = source.split(start)
    finish = content.index(end)
    return start + content[:finish]

tick = block("src/aprs/task.cpp", "        if (config.tlm0_en)\n", "\n    }\n}")
assert tick.rstrip().endswith("        }")
assert tick.count("sendTelemetry_0(") == 5
(build / "tick.inc").write_text(tick + "\n")

defaults = block("src/config/init.cpp", "    // Telemetry_0\n", "    //--Position")
(build / "defaults.inc").write_text(defaults)
decl = block("include/main.h", "typedef struct dataTLM_struct\n", "} dataTLMType;")
(build / "main.h").write_text(
    '#pragma once\n#include "Arduino.h"\n#include "config.h"\n'
    + decl + "} dataTLMType;\n"
)
