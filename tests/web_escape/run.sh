#!/bin/sh
# Received and stored text must reach the browser as text on every page that shows it.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib=../../lib/LibAPRS_LoRa
python3 -B settings.py
python3 - "$tmp" <<'PY'
from pathlib import Path
import re
import sys

out = Path(sys.argv[1])
web = Path('../../src/web/webservice.cpp').read_text()
icon = re.search(r'^static void formatAprsSymbolIcon\(.*?^}', web, re.M | re.S).group()
heard = web[web.index('void event_lastHeard('):web.index('String event_chatMessage(')]
start = web.index('static bool aprsDecodePkg(')
detail = web[start:web.index('void handle_default(')]
(out / 'pages.inc').write_text('\n'.join([icon, heard, detail]))
# Scripts may only use innerHTML for these values.
allowed = {
    "e.data": "chat table from event_chatMessage, escaped in the firmware",
    '\\"\\"': "clears a table",
    "`\\n": "last heard row from event_lastHeard, escaped in the firmware",
    "'   '+ fileName[fileName.length-1]": "file that the user picked",
    "'Error checking version: ' + c": "HTTP status text of the device",
    "'Error: ' + c": "HTTP status text of the device",
}
for value in re.findall(r'innerHTML ?= ?(.*?)(?:;|"$)', re.sub(r'^\s*//.*$', '', web, flags=re.M), re.M):
    literal = re.fullmatch(r"'[^'+]*'|\\\"[^+]*\\\"", value)
    if not literal and value not in allowed:
        sys.exit(f'innerHTML with an unchecked value: {value}')
PY
"${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../ax25/host -I"$lib" -c "$lib/AX25.cpp" -o "$tmp/ax25.o"
"${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../ax25/host -I"$lib" -c "$lib/CRC-CCIT.c" -o "$tmp/crc.o"
for source in ../../src/aprs/parse_*.cpp; do
    "${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../packet_history -I../../include -ffunction-sections -fdata-sections \
        -c "$source" -o "$tmp/$(basename "$source" .cpp).o"
done
for slots in 20 30; do
    "${CXX:-c++}" -std=gnu++17 -g -O1 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-format-truncation \
        -Wno-sign-compare -Wno-unused-variable -ftrivial-auto-var-init=pattern -fsanitize=address,undefined \
        -pthread -funsigned-char -DPKGLISTSIZE=$slots -DTLMLISTSIZE=5 \
        -I../packet_history -I../ax25/host -I../realtime -I../../include -I../../src/aprs -I../../src/web \
        -I"$lib" -I"$tmp" test.cpp ../../src/aprs/history.cpp ../../src/aprs/packet_type.cpp \
        ../../src/aprs/telemetry_owner.cpp "$tmp"/parse_*.o "$tmp/ax25.o" "$tmp/crc.o" \
        -ffunction-sections -Wl,--gc-sections -o "$tmp/test"
    ASAN_OPTIONS=detect_leaks=0 "$tmp/test" "$tmp/heard.json"
    python3 - "$tmp/heard.json" <<'PY'
import html
import json
import sys

# JSON.parse in the page refuses the same input as this strict parser.
rows = [json.loads(line) for line in open(sys.argv[1], encoding='latin-1')]
assert len(rows) == 4
hostile, longest, plain, ais = rows
for row in hostile + longest + plain:
    for key in ('callsign', 'path'):
        assert not set(row[key]) & set('<>"\'\\'), row
assert [html.unescape(r['callsign']) for r in hostile] == ['<b>"x\\\'(N0CALL-1)', '<i&"\\']
assert html.unescape(hostile[0]['path']) == 'DIGI(RF1): <img src=x>,"a\\\tb*'
assert html.unescape(hostile[1]['path']) == "INET:<u>'"
assert len(longest) == len({r['idx'] for r in longest}) in (20, 30)
assert plain[0]['callsign'] == 'N0CALL-1' and plain[0]['path'] == 'DIGI(RF1): ' + ','.join(['N0CALL-10*'] * 8)
assert plain[0]['freqErr'] == '-12345Hz' and [r['freqErr'] for r in ais] == ['-', '-']
PY
done
echo "Web escape tests passed"
