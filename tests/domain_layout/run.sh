#!/bin/sh
set -eu
if [ "$#" -gt 1 ]; then
    echo "Usage: $0 [project-root]" >&2
    exit 2
fi
python3 - "${1:-$(dirname "$0")/../..}" <<'PY'
from pathlib import Path
import re
import sys

root = Path(sys.argv[1]).resolve()
for name in ("src", "include", "tests"):
    if not (root / name).is_dir():
        sys.exit(f"Missing project directory: {root / name}")

implementation_include = re.compile(
    r'^[ \t]*#[ \t]*include(?:[ \t]|\\\n)*[<"][^>"\n]+\.(?:cpp|inc)[>"]',
    re.MULTILINE,
)
# Match literal project paths used by the test harnesses, including $root.
production_reference = re.compile(
    r'(?<![\w./-])(?:\.\.?/|\$root/|\$\{root\}/)*'
    r'(?:src|include)/[\w./-]+\.inc(?![\w.-])'
)

# ESP-IDF defines these two as macros and the host does not, so a function with such a name
# passes every host test and breaks every board.
sdk_macro = re.compile(r'\b(?:un)?likely[ \t]*\(')

# Our own files are snake_case, and a header ends in .h. These came with LibAPRS, or are fonts.
file_name = re.compile(r'[a-z0-9]+(?:_[a-z0-9]+)*')
foreign_names = {"AX25.cpp", "AX25.h", "CRC-CCIT.c", "CRC-CCIT.h", "FIFO.h", "HDLC.h", "KISS.cpp", "KISS.h",
                 "LibAPRS.cpp", "LibAPRSesp.h"}
bad_names = 0
own = [path for directory in ("src", "include", "lib/LibAPRS_LoRa") for path in (root / directory).rglob("*")
       if (path.is_dir() or path.suffix in (".c", ".cpp", ".h", ".hpp")) and path.name not in foreign_names
       and "Font" not in path.parts]
for path in sorted([*own, *(path for path in (root / "tests").iterdir() if path.is_dir())]):
    if path.name != "__pycache__" and (path.suffix == ".hpp" or not file_name.fullmatch(path.stem)):
        print(f"{path.relative_to(root)}: name is not snake_case or header is not .h")
        bad_names += 1

# A board is known by its profile. The other choices for a new device may ask for its name.
# The macro of a board has the name of its header, with more or less capitals.
board_names = {path.stem for path in (root / "include/board/profiles").glob("*.h")}
board_names |= {"bv5dj_board", "heltec_v3_gps", "heltec_htit_tracker", "buoy"}  # buoy: the role
assert {"buoy", "own_board", "t_beam_s3_1w"} <= board_names
board_condition = re.compile(r"^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif)\b.*\b(?:" + "|".join(sorted(board_names)) + r")\b", re.I)
may_name_boards = {"include/board/profile.h", "include/core/features.h", "src/config/board_defaults.cpp"}
board_conditions = 0

inc_files = implementation_includes = stale_references = sdk_names = 0
for directory in ("src", "include", "lib/LibAPRS_LoRa"):
    for path in sorted((root / directory).rglob("*")):
        if path.suffix not in (".c", ".cpp", ".h", ".hpp"):
            continue
        relative = path.relative_to(root)
        names_boards = str(relative) in may_name_boards or relative.is_relative_to("include/board/profiles")
        for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if not names_boards and board_condition.match(line):
                print(f"{relative}:{number}: the name of a board, use its profile: {line.strip()}")
                board_conditions += 1
            if sdk_macro.search(line):
                print(f"{path.relative_to(root)}:{number}: a macro of ESP-IDF: {line.strip()}")
                sdk_names += 1
for directory in ("src", "include"):
    for path in sorted((root / directory).rglob("*")):
        if not path.is_file():
            continue
        relative = path.relative_to(root)
        if path.suffix == ".inc":
            print(f"{relative}: production .inc file")
            inc_files += 1
        content = path.read_text(encoding="utf-8", errors="replace")
        for match in implementation_include.finditer(content):
            line = content.count("\n", 0, match.start()) + 1
            print(f"{relative}:{line}: {match.group().strip()}")
            implementation_includes += 1

for path in sorted((root / "tests").rglob("*")):
    if not path.is_file():
        continue
    content = path.read_text(encoding="utf-8", errors="replace")
    for match in production_reference.finditer(content):
        line = content.count("\n", 0, match.start()) + 1
        print(f"{path.relative_to(root)}:{line}: stale reference {match.group()}")
        stale_references += 1

# A feature of platformio.ini whose conditions have left the function bodies. What remains
# are declarations, tables, includes and whole definitions; the number must not grow.
feature_limits = {"MQTT": 5, "LOG_FILE": 6, "PPPOS": 6, "BLUETOOTH": 3, "RF2": 10, "SDCARD": 9, "NO_WIREGUARD": 2, "FW_HAS_FAN": 2, "FW_HAS_DISPLAY": 4, "OLED": 7, "ST7735_160x80": 5, "SSD1306_72x40": 1, "FW_HAS_AXP2101": 15, "FW_HAS_AXP152": 12, "FW_HAS_IP5306": 2, "FW_HAS_PCF85063": 3, "FW_HAS_PIXELS": 1, "FW_HAS_ENCODER": 1, "BOARD_HAS_PSRAM": 2, "FW_IS_BUOY": 5}
feature_conditions = 0
for feature, limit in feature_limits.items():
    condition = re.compile(rf'^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif)\b.*\b{feature}\b', re.MULTILINE)
    count = sum(len(condition.findall(path.read_text(encoding="utf-8-sig", errors="replace")))
                for directory in ("src", "include", "lib/LibAPRS_LoRa") for path in (root / directory).rglob("*")
                if path.suffix in (".c", ".cpp", ".h"))
    if count > limit:
        print(f"{count} conditions on {feature}, at most {limit}: call a stub or use include/core/features.h")
        feature_conditions += 1

# A generic layer does not know a feature: a driver outside the bus is data to it.
for directory in ("src/bus", "include/bus"):
    for path in sorted((root / directory).rglob("*")):
        if path.is_file() and re.search(r'PPP|[Pp]pp(?![a-z])', path.read_text(encoding="utf-8", errors="replace")):
            print(f"{path.relative_to(root)}: the bus names the modem, see bus/uart.h ExternalUart")
            feature_conditions += 1

print(f"Domain layout: {inc_files} production .inc files, "
      f"{implementation_includes} implementation includes, "
      f"{stale_references} stale test references, {sdk_names} names of ESP-IDF macros, {bad_names} bad file names, "
      f"{board_conditions} conditions with the name of a board")
sys.exit(bool(inc_files or implementation_includes or stale_references or sdk_names or bad_names or board_conditions
              or feature_conditions))
PY
