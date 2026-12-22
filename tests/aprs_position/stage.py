"""Build the real APRS position scheduler blocks against host mocks."""
from pathlib import Path
import sys

root, build = map(Path, sys.argv[1:])
task = (root / "src/aprs/task.cpp").read_text()
main = (root / "include/main.h").read_text()


def block(start, end, name):
    assert task.count(start) == 1, start
    text = task.split(start)[1].split(end)[0]
    (build / name).write_text(start + text)


block("// Format and queue one position report.", "} // namespace", "queue.inc")
block("        if (config.trk_en)\n", "        // LOAD DATA incomming", "tracker.inc")
block("            if (config.igate_bcn)\n", "            // IGATE send to inet", "igate.inc")
block("            if (config.digi_bcn)\n", "            // Repeater packet", "digi.inc")

constants = [line for line in main.splitlines()
             if line.startswith(("#define RADIOLIB_APRS_MIC_E_", "#define LOG_", "#define TXCH_"))]
decl = main.split("typedef struct dataTLM_struct\n")[1].split("} dataTLMType;")[0]
(build / "main.h").write_text(
    '#pragma once\n#include "Arduino.h"\n#include "config.h"\n' +
    "\n".join(constants) + "\ntypedef struct dataTLM_struct\n" + decl + "} dataTLMType;\n"
)
