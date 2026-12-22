#!/bin/sh
# AIS to APRS conversion under AddressSanitizer: a received message must
# never write past a buffer. Uses the Arduino mock of the radio oracle.
set -eu
cd "$(dirname "$0")"
lib=${AIS_LIB:-../../lib/LibAPRS_LoRa}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# The sign extension in ais.cpp shifts a negative int, which C++17 leaves
# to the compiler; GCC defines it.
"${CXX:-c++}" -std=gnu++17 -O1 -g -funsigned-char -w \
    -fsanitize=address,undefined -fno-sanitize=shift-base -fno-sanitize-recover=all -fno-omit-frame-pointer \
    -Wl,--wrap=calloc -I../radio_oracle/mock -I"$lib" test.cpp "$lib/ais.cpp" -o "$tmp/check"
"$tmp/check"
