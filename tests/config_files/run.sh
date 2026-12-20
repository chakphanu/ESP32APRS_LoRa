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
# Exercise the production handlers and registered route with a mock request.
for name in ('handle_delete', 'handle_format'):
    match = re.search(r'^void ' + name + r'\(.*?^\}', source, re.M | re.S)
    assert match, name
    (out / (name + '.inc')).write_text(match.group())
match = re.search(r'^\tif \(request->hasArg\("delete"\).*?^\t\}', source, re.M | re.S)
assert match
storage = match.group()
# Include conditional compilation surrounding the predicate if present.
(out / 'storage.inc').write_text('void storageDelete(AsyncWebServerRequest *request) {\n' + storage + '\n}\n')
match = re.search(r'^\tasync_server.on\("/upload", HTTP_POST,.*?\);[^\n]*', source, re.M | re.S)
assert match
(out / 'route.inc').write_text(match.group())
PY
for sd in no yes; do
    flags=""
    if [ "$sd" = yes ]; then
        flags="-DSDCARD"
    fi
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -g -O1 $flags \
        -I. -I../../include -I../../src/web -I"$tmp" test.cpp ../../src/web/config_files.cpp -o "$tmp/test"
    "$tmp/test" "$@"
done
