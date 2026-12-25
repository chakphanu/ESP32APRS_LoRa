#!/bin/sh
# The list and the detail of the heard stations, from the real history and parser.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib=../../lib/LibAPRS_LoRa
for source in "$lib/AX25.cpp" "$lib/CRC-CCIT.c"; do
    "${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../ax25/host -I"$lib" -c "$source" -o "$tmp/$(basename "$source").o"
done
for source in ../../src/aprs/parse_*.cpp; do
    "${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../packet_history -I../../include -ffunction-sections -fdata-sections \
        -c "$source" -o "$tmp/$(basename "$source" .cpp).o"
done
for size in "20 -DRF2" 30; do
    "${CXX:-c++}" -std=gnu++17 -g -O1 -DOWN_BOARD -DFW_BOARD=own_board -Wall -Wextra -Werror -Wno-format-truncation -ftrivial-auto-var-init=pattern -fsanitize=address,undefined \
        -pthread -funsigned-char -DTLMLISTSIZE=5 -DPKGLISTSIZE=$size -Imock \
        -I../packet_history -I../ax25/host -I../realtime -I../../include -I../../src/aprs -I../../src/web -I"$lib" \
        test.cpp ../../src/web/api_stations.cpp ../../src/web/stations.cpp ../../src/aprs/history.cpp ../../src/aprs/packet_type.cpp \
        ../../src/aprs/telemetry_owner.cpp ../memory_ledger/stub.cpp "$tmp"/*.o -ffunction-sections -Wl,--gc-sections -o "$tmp/test"
    "$tmp/test" > "$tmp/answers"
    # The strict parser refuses what JSON.parse refuses.
    python3 -c 'import json, sys; [json.loads(line) for line in open(sys.argv[1], encoding="latin-1")]' "$tmp/answers"
done
echo "Heard stations passed"
