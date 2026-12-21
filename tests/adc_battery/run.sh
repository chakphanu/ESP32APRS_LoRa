#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/adc-battery.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
for board in HELTEC_HTIT_TRACKER HELTEC_V3_GPS APRS_LORA_HT T_BEAM_S3_1W NAWS4; do
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -D"$board" \
        -Imock -I../../include test.cpp ../../src/board/battery.cpp -o "$tmp/test"
    printf "%s\n" "$board"
    "$tmp/test" failure
    "$tmp/test"
done
