#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d /tmp/multipart_lifecycle.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
python3 - "$tmp" <<'PY'
from pathlib import Path
import re
import sys

source = Path('../../lib/ESPAsyncWebServer-esphome/src/WebRequest.cpp').read_text()
out = Path(sys.argv[1])
destructor = re.search(r'^AsyncWebServerRequest::~AsyncWebServerRequest\(\)\{.*?^\}', source, re.M | re.S)
assert destructor
(out / 'destructor.inc').write_text(destructor.group())
# Exercise the actual buffer release at a complete multipart boundary.
boundary = re.search(r'free\(_itemBuffer\);\s*_itemBuffer = NULL;', source)
assert boundary
(out / 'boundary.inc').write_text(boundary.group())
PY
"${CXX:-c++}" -std=c++17 -O0 -Wall -Wextra -Werror -I"$tmp" multipart_test.cpp \
    -Wl,--wrap=free -o "$tmp/test"
"$tmp/test"
