#!/bin/sh
# The IPC task stacks. Usage: run.sh [tree].
set -eu
ulimit -c 0
cd "$(dirname "$0")"
tree=$(realpath "${1:-../..}")
tmp=$(mktemp -d "${TMPDIR:-/tmp}/ipc-stack.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
for single in 0 1; do
    "${CXX:-g++}" -std=gnu++17 -Os -Wall -Wextra -Werror -DCONFIG_FREERTOS_UNICORE="$single" \
        -Imock -I"$tree/include" test.cpp "$tree/src/board/ipc_stack.cpp" -o "$tmp/test"
    "$tmp/test"
done

# The wrapper does nothing unless every environment links through it.
python3 -I - "$tree" <<'PY'
from pathlib import Path
import configparser
import sys

root = Path(sys.argv[1])
ini = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=(";",))
ini.read(root / "platformio.ini")
assert "post:tools/ipc_stack.py" in ini["env"]["extra_scripts"].split()
overrides = [name for name in ini.sections() if name != "env" and "extra_scripts" in ini[name]]
assert not overrides, f"extra_scripts replaced in {overrides}"


class Env:
    flags = []

    def __init__(self, stage="Inactive"):
        self.stage, self.flags = stage, []

    def get(self, key):
        return self.stage if key == "ARDUINO_LIB_COMPILE_FLAG" else None

    def Append(self, LINKFLAGS):
        self.flags += LINKFLAGS


env = Env()
exec((root / "tools/ipc_stack.py").read_text(), {"Import": lambda name: None, "env": env})
assert env.flags == ["-Wl,--wrap=xTaskCreatePinnedToCore"]
# The pass that builds the core libraries has no wrapper to link to.
env = Env("Build")
exec((root / "tools/ipc_stack.py").read_text(), {"Import": lambda name: None, "env": env})
assert env.flags == []
PY
echo "ipc stack: passed"
