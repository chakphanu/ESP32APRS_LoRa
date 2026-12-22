#!/usr/bin/env python3
"""Only a user, a load and the defaults change the settings.

A value that the firmware derives from them belongs to its own module: in the settings
the next save stores it, and a trial of signed commands cannot start before that save.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
WRITERS = ("src/commands/", "src/config/", "src/settings/", "src/web/api_settings.cpp", "src/web/api_device.cpp",
           "src/messaging/signed_at.cpp",  # Ends a mode that has no key any more.
           "src/web/config_files.cpp")  # The upload of a settings file ends the mode too.
MEMBER = r"(?<![\w.>])config\.(\w+)(?:\.\w+|\[[^\]]*\])*"
WRITE = re.compile(rf"{MEMBER}\s*(?:[-+|&^*/%]|<<|>>)?=(?!=)|{MEMBER}\s*(?:\+\+|--)|(?:\+\+|--){MEMBER}|"
                   rf"\b(?:strn?cpy|strlcpy|strn?cat|strlcat|v?sn?printf|mem(?:cpy|set|move))\(\s*&?{MEMBER}|"
                   r"(?<![\w.>])(config)\s*=(?!=)")

header = (ROOT / "include/config.h").read_text()
struct = header[header.index("typedef struct Config_Struct"):header.index("} Configuration;")]
members = {"config"} | set(re.findall(r"^\t[\w:]+\s+(\w+)(?:\[[^;]*)?\s*(?:=[^;]*)?;", struct, re.M))
assert {"wifi_mode", "sensor", "rf", "message_commands", "uart2_enable", "path"} <= members

failed = False
for path in sorted([*(ROOT / "src").rglob("*"), *(ROOT / "lib/LibAPRS_LoRa").rglob("*")]):
    name = path.relative_to(ROOT).as_posix()
    if path.suffix not in (".cpp", ".h", ".hpp") or name.startswith(WRITERS):
        continue
    text = re.sub(r"//[^\n]*|/\*.*?\*/", lambda comment: "\n" * comment[0].count("\n"),
                  path.read_text(errors="replace"), flags=re.S)
    if not re.search(r'#include "(?:[\w/]*/)?(?:config|main)\.h"', text):
        continue  # Another variable of this name.
    for match in WRITE.finditer(text):
        if next(filter(None, match.groups())) in members:
            failed = True
            print(f"{name}:{text.count(chr(10), 0, match.start()) + 1}: {match[0].strip()}")
if failed:
    sys.exit("These lines change the settings")
print("Only the owners of the settings write them")
