#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib=../../lib/LibAPRS_LoRa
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
        -I../../src/aprs -I../../src/web -I"$lib" test.cpp telemetry_fields.cpp comments.cpp messages.cpp weather_ui.cpp ../../src/aprs/history.cpp ../../src/web/stations.cpp \
        ../../src/aprs/packet_type.cpp ../../src/aprs/telemetry_owner.cpp ../memory_ledger/stub.cpp "$tmp"/parse_*.o "$tmp/ax25.o" "$tmp/crc.o" \
        -Wl,--gc-sections -Wl,--wrap=malloc -o "$tmp/test"
    "$tmp/test"
done
