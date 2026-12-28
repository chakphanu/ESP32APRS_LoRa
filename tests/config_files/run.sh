#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d /tmp/config_files.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
python3 - "$tmp" <<'PY'
from pathlib import Path
import re
import sys

source = Path('../../src/web/webservice.cpp').read_text()
out = Path(sys.argv[1])
# Exercise the registered route with a mock request.
match = re.search(r'^\tasync_server.on\("/upload", HTTP_POST,.*?\);[^\n]*', source, re.M | re.S)
assert match
(out / 'route.inc').write_text(match.group())
PY
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -g -O1 \
    -I. -I../../include -I../../src/web -I../../src -I"$tmp" test.cpp ../../src/web/config_files.cpp ../../src/storage/flash_gate.cpp -o "$tmp/test"
"$tmp/test" "$@"
