#!/bin/sh
set -eu
cd "$(dirname "$0")"
lib=../../lib/LibAPRS_LoRa
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -I../ax25/host -I"$lib" \
    test.cpp "$lib/modem_bits.cpp" "$lib/AX25.cpp" "$lib/CRC-CCIT.c" -o "$tmp/check"
"$tmp/check"
