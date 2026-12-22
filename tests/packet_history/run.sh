#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib=../../lib/LibAPRS_LoRa
# Compile the actual Web rendering blocks against small output mocks.
# tests/popup draws the popups.
python3 - "$tmp" <<'PY'
from pathlib import Path
import re
import sys

out = Path(sys.argv[1])
for path, predicate, name, expected in [
        ('../../src/web/webservice.cpp', 'tlm->bits_valid', 'web_bits', 1)]:
    source = Path(path).read_text()
    pattern = r'^([ \t]*)if \(' + re.escape(predicate) + r'\)\n\1\{\n.*?^\1\}'
    matches = list(re.finditer(pattern, source, re.M | re.S))
    assert len(matches) == expected
    for i, match in enumerate(matches):
        (out / f'{name}_{i}.inc').write_text(match.group() + '\n')
# Compile both real Web decode paths with the normal parser and history.
web = Path('../../src/web/webservice.cpp').read_text()
match = re.search(r'^static bool aprsDecodePkg\(.*?^}', web, re.M | re.S)
(out / 'web_decode.inc').write_text(match.group() + '\n')
message = re.search(r'^([ \t]*)if \(\(aprs.packettype & T_MESSAGE\) && aprs.msg.body != NULL\)\n\1\{\n.*?^\1\}', web, re.M | re.S)
(out / 'web_message.inc').write_text(message.group() + '\n')
list_source = web[web.index('void event_lastHeard('):]
match = re.search(r'^[ \t]*aprs\.buf_len = .*?if \(aprsParse\.parse_aprs\(&aprs\)\)', list_source, re.M | re.S)
decode = match.group().rsplit('if (aprsParse.parse_aprs(&aprs))', 1)[0]
(out / 'web_list_decode.inc').write_text(decode + 'return aprsParse.parse_aprs(&aprs);\n')
# Test the Web icon and weather rows.
list_icon = re.search(r'^\s*char fileImg\[.*?(?=^\s*if \(aprs.srcname_len)', list_source, re.M | re.S)
(out / 'web_list_icon.inc').write_text(list_icon.group() + '\n')
detail_icon = re.search(r'^\s*char iconFile\[.*?(?=^\s*buf\[0\])', web, re.M | re.S)
(out / 'web_detail_icon.inc').write_text(detail_icon.group() + '\n')
detail_symbol = re.search(r'^\s*char sym\[8\];.*?row\("Symbol", sym\);', web, re.M | re.S)
(out / 'web_detail_symbol.inc').write_text(detail_symbol.group() + '\n')
weather = re.search(r'^([ \t]*)if \(aprs.packettype & T_WX\)\n\1\{\n.*?^\1\}', web, re.M | re.S)
(out / 'web_weather.inc').write_text(weather.group() + '\n')
helper = re.search(r'^static void formatAprsSymbolIcon\(.*?^}', web, re.M | re.S)
(out / 'symbol_ui_helpers.inc').write_text(helper.group() + '\n')

PY
# Link the real AX.25 validator using the AX.25 host test flags.
"${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../ax25/host -I"$lib" \
    -c "$lib/AX25.cpp" -o "$tmp/ax25.o"
"${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../ax25/host -I"$lib" \
    -c "$lib/CRC-CCIT.c" -o "$tmp/crc.o"
# Build the production parser and classifier with the same host shims.
for source in ../../src/aprs/parse_*.cpp; do
    "${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I. -I../../include \
        -ffunction-sections -fdata-sections \
        -c "$source" -o "$tmp/$(basename "$source" .cpp).o"
done
# Keep both history sizes and exercise the PSRAM telemetry capacity.
for sizes in 1:5 30:5 30:100; do
    slots=${sizes%:*}
    telemetry=${sizes#*:}
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -pthread -I. -I../ax25/host \
        -funsigned-char -DPKGLISTSIZE=$slots -DTLMLISTSIZE=$telemetry -I../realtime -I../../include \
        -I../../src/aprs -I"$lib" -I"$tmp" test.cpp telemetry_fields.cpp comments.cpp messages.cpp weather_ui.cpp ../../src/aprs/history.cpp \
        ../../src/aprs/packet_type.cpp ../../src/aprs/telemetry_owner.cpp "$tmp"/parse_*.o "$tmp/ax25.o" "$tmp/crc.o" \
        -Wl,--gc-sections -Wl,--wrap=malloc -o "$tmp/test"
    "$tmp/test"
done
