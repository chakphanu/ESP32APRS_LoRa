#!/usr/bin/env bash
# Builds one test that includes library.cpp to reach the statics of the library,
# with the fake HAL and the fixture of this directory.
# Usage: build.sh tree test.cpp output [compiler flags...]
set -eu
oracle=$(cd "$(dirname "$0")" && pwd)
lib="$1/lib/LibAPRS_LoRa"
tree=$1 source=$2 output=$3
shift 3
. "$oracle/sources.sh"
"${CXX:-g++}" -std=gnu++17 -O1 -g -funsigned-char -w -fsanitize=address,undefined -fno-sanitize-recover=all "$@" \
    -I "$oracle" -I "$oracle/mock" -I "$lib" -I "$tree/include" -I "$tree/src" \
    "$source" "$tree/src/radio/chip_settings.cpp" "$oracle/fake_hal.cpp" "${sources[@]}" "$lib/CRC-CCIT.c" -o "$output"
