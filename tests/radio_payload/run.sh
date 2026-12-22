#!/bin/sh
set -eu
cd "$(dirname "$0")"
lib=../../lib/LibAPRS_LoRa
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cxx=${CXX:-c++}
set -- -std=gnu++17 -Os -funsigned-char -I"$lib"
if [ "${SAN:-0}" = 1 ]; then
    set -- "$@" -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
fi
# The payload component must compile without Arduino or a mock platform.
"$cxx" "$@" -Wall -Wextra -Werror -c "$lib/radio_payload.cpp" -o "$tmp/payload.o"
"$cxx" "$@" -I../ax25/host test.cpp "$tmp/payload.o" "$lib/modem_bits.cpp" \
    "$lib/AX25.cpp" "$lib/CRC-CCIT.c" -o "$tmp/check"
"$tmp/check"
