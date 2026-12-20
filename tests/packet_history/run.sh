#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sed -n '/^typedef struct rfRxInfoStruct$/,/^} pkgListType;/p; /^typedef struct Telemetry_struct$/,/^} TelemetryType;/p' \
    ../../include/main.h > "$tmp/records.h"
sed -n '/^bool isValidToken(/,/^}/p' ../../lib/LibAPRS_LoRa/AX25.cpp > "$tmp/token.inc"
for slots in 1 30; do
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -pthread -I"$tmp" -I../ax25/host \
        -funsigned-char -DPKGLISTSIZE=$slots -I../realtime -I../../include \
        -I../../lib/LibAPRS_LoRa test.cpp -o "$tmp/test"
    "$tmp/test"
done
