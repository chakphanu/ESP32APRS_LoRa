#!/bin/sh
# Received WiFi data that outlives its interface. Usage: run.sh [tree].
set -eu
ulimit -c 0
cd "$(dirname "$0")"
tree=$(realpath "${1:-../..}")
tmp=$(mktemp -d "${TMPDIR:-/tmp}/wifi-rx.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=gnu++17 -Os -Wall -Wextra -Werror -fsanitize=address,undefined \
    -Imock test.cpp "$tree/src/network/wifi_rx.cpp" -o "$tmp/test"
"$tmp/test"

# The copy does nothing unless every environment links through it.
python3 -I - "$tree" <<'PY'
from pathlib import Path
import configparser
import sys

root = Path(sys.argv[1])
ini = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=(";",))
ini.read(root / "platformio.ini")
assert "post:tools/wifi_rx.py" in ini["env"]["extra_scripts"].split()
overrides = [name for name in ini.sections() if name != "env" and "extra_scripts" in ini[name]]
assert not overrides, f"extra_scripts replaced in {overrides}"


class Env:
    flags = []

    def Append(self, LINKFLAGS):
        self.flags += LINKFLAGS


env = Env()
exec((root / "tools/wifi_rx.py").read_text(), {"Import": lambda name: None, "env": env})
assert env.flags == ["-Wl,--wrap=esp_pbuf_allocate"]
PY
echo "wifi rx: passed"
