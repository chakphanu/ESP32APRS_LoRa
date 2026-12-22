#!/bin/sh
set -eu
cd "$(dirname "$0")"
lib=../../lib/LibAPRS_LoRa
exe=$(mktemp)
trap 'rm -f "$exe"' EXIT
"${CXX:-c++}" -std=gnu++17 -Os -g -fsanitize=address -funsigned-char -Ihost -I"$lib" \
    codec.cpp "$lib/AX25.cpp" "$lib/CRC-CCIT.c" -o "$exe"
"$exe"
