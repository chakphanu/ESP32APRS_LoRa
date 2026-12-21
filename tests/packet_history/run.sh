#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib=../../lib/LibAPRS_LoRa
# Compile the actual digital rendering blocks against small output mocks.
python3 - "$tmp" <<'PY'
from pathlib import Path
import re
import sys

out = Path(sys.argv[1])
for path, predicate, name, expected in [
        ('../../src/web/webservice.cpp', 'tlm->bits_valid', 'web_bits', 1),
        ('../../src/display/popup.cpp', 'tlm.bits_valid', 'popup_bits', 2)]:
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
# Exercise the production message copy and print statements for each screen.
popup = Path('../../src/display/popup.cpp').read_text()
branches = re.findall(r'^([ \t]*)else if \(aprs.packettype & T_MESSAGE\)\n\1\{\n(.*?)^\1\}', popup, re.M | re.S)
assert len(branches) == 3
for i, (_, branch) in enumerate(branches):
    body = re.search(r"^[ \t]*text\[0\] = .*?display.println\(text\);", branch, re.M | re.S)
    (out / f'popup_message_body_{i}.inc').write_text(body.group() + '\n')
    if i > 0:
        header = re.search(r'^[ \t]*display.setCursor\([^\n]+\);\n[ \t]*display.print\("MESSAGE"\);.*?display.print\("}"\);', branch, re.M | re.S)
        (out / f'popup_message_header_{i}.inc').write_text(header.group() + '\n')
list_source = web[web.index('void event_lastHeard('):]
match = re.search(r'^[ \t]*aprs\.buf_len = .*?if \(aprsParse\.parse_aprs\(&aprs\)\)', list_source, re.M | re.S)
decode = match.group().rsplit('if (aprsParse.parse_aprs(&aprs))', 1)[0]
(out / 'web_list_decode.inc').write_text(decode + 'return aprsParse.parse_aprs(&aprs);\n')
PY
# Link the real AX.25 validator using the AX.25 host test flags.
"${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../ax25/host -I"$lib" \
    -c "$lib/AX25.cpp" -o "$tmp/ax25.o"
"${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../ax25/host -I"$lib" \
    -c "$lib/CRC-CCIT.c" -o "$tmp/crc.o"
# Build the production parser and classifier with the same host shims.
"${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I. -I../../include \
    -ffunction-sections -fdata-sections \
    -c ../../src/aprs/parse_aprs.cpp -o "$tmp/parser.o"
# Keep both history sizes and exercise the PSRAM telemetry capacity.
for sizes in 1:5 30:5 30:100; do
    slots=${sizes%:*}
    telemetry=${sizes#*:}
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -pthread -I. -I../ax25/host \
        -funsigned-char -DPKGLISTSIZE=$slots -DTLMLISTSIZE=$telemetry -I../realtime -I../../include \
        -I../../src/aprs -I"$lib" -I"$tmp" test.cpp telemetry_fields.cpp comments.cpp messages.cpp ../../src/aprs/history.cpp \
        ../../src/aprs/packet_type.cpp ../../src/aprs/telemetry_owner.cpp "$tmp/parser.o" "$tmp/ax25.o" "$tmp/crc.o" \
        -Wl,--gc-sections -Wl,--wrap=malloc -o "$tmp/test"
    "$tmp/test"
done
