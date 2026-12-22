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

inc_files = implementation_includes = stale_references = sdk_names = 0
for directory in ("src", "include", "lib/LibAPRS_LoRa"):
    for path in sorted((root / directory).rglob("*")):
        if path.suffix not in (".c", ".cpp", ".h", ".hpp"):
            continue
        for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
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

print(f"Domain layout: {inc_files} production .inc files, "
      f"{implementation_includes} implementation includes, "
      f"{stale_references} stale test references, {sdk_names} names of ESP-IDF macros")
sys.exit(bool(inc_files or implementation_includes or stale_references or sdk_names))
PY
