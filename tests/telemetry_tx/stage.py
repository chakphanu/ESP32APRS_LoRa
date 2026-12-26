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

again = block("src/aprs/task.cpp", "        if (const uint8_t asked = reportRequests.exchange(0))\n",
              "        timerAPRS = micros()")
(build / "again.inc").write_text(again)
tick = block("src/aprs/task.cpp", "        if (config.tlm0_en)\n", "\n    }\n}")
assert tick.rstrip().endswith("        }")
assert tick.count("sendTelemetry_0_metadata()") == 1
assert tick.count("sendTelemetry_0_data()") == 1
(build / "tick.inc").write_text(tick + "\n")

# Compile the shared position schedule and its actual role bindings. The
# calls at the three report sites include the tracker-only standing rule.
schedule = block("src/aprs/task.cpp", "struct PositionTelemetrySchedule\n", "} // namespace")
(build / "position_schedule.inc").write_text(schedule)
for role, writer, binding in (
    ("trk", "extra", "trackerTelemetry"),
    ("igate", "telemetry", "igateTelemetry"),
    ("digi", "telemetry", "digiTelemetry"),
):
    start = f"appendScheduledTelemetry({writer}, {binding}"
    call = block("src/aprs/task.cpp", start, ";\n")
    (build / f"{role}_tick.inc").write_text(call + ";\n")

defaults = block("src/config/defaults.cpp", "    // Telemetry_0\n", "    //--Position")
(build / "defaults.inc").write_text(defaults)
decl = block("include/main.h", "typedef struct dataTLM_struct\n", "} dataTLMType;")
(build / "main.h").write_text(
    '#pragma once\n#include "Arduino.h"\n#include "config.h"\n#include "aprs/intervals.h"\n'
    + decl + "} dataTLMType;\n"
)
