#!/bin/sh
# Received and stored text must reach the browser as text in the pages that the firmware builds.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B settings.py
python3 - <<'PY'
from pathlib import Path
import re
import sys

web = Path('../../src/web/webservice.cpp').read_text()
# Scripts may only use innerHTML for these values.
allowed = {
    "e.data": "chat table from event_chatMessage, escaped in the firmware",
    '\\"\\"': "clears a table",
    "'   '+ fileName[fileName.length-1]": "file that the user picked",
    "'Error checking version: ' + c": "HTTP status text of the device",
    "'Error: ' + c": "HTTP status text of the device",
}
for value in re.findall(r'innerHTML ?= ?(.*?)(?:;|"$)', re.sub(r'^\s*//.*$', '', web, flags=re.M), re.M):
    literal = re.fullmatch(r"'[^'+]*'|\\\"[^+]*\\\"", value)
    if not literal and value not in allowed:
        sys.exit(f'innerHTML with an unchecked value: {value}')
PY
"${CXX:-c++}" -std=gnu++17 -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -I../../src/web test.cpp -o "$tmp/test"
"$tmp/test"
echo "Web escape tests passed"
