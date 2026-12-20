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
# Keep the reduced table sizes and parser stub used by the ownership tests.
for slots in 1 30; do
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -pthread -I. -I../ax25/host \
        -funsigned-char -DPKGLISTSIZE=$slots -DTLMLISTSIZE=5 -I../realtime -I../../include \
        -I../../src/aprs -I"$lib" test.cpp ../../src/aprs/history.cpp \
        "$tmp/ax25.o" "$tmp/crc.o" -Wl,--wrap=malloc -o "$tmp/test"
    "$tmp/test"
done
