#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^typedef struct rfRxInfoStruct$/,/^} pkgListType;/p' ../../include/main.h > "$tmp/records.h"
sed -n '/^int pkgList_Find(/,/^void sort(/{ /^void sort(/!p; }; /^static bool storePacketLine(/,$p' \
    ../../src/aprs/list.inc > "$tmp/history.inc"
sed -n '/^bool isValidToken(/,/^}/p' ../../lib/LibAPRS_LoRa/AX25.cpp >> "$tmp/history.inc"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -I"$tmp" -I../ax25/host \
    -funsigned-char -I../../lib/LibAPRS_LoRa test.cpp -o "$tmp/test"
"$tmp/test"
