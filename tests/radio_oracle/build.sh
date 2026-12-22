#!/usr/bin/env bash
# Builds one test that includes library.cpp to reach the statics of LibAPRS.cpp,
# with the fake HAL and the fixture of this directory.
# Usage: build.sh tree test.cpp output [compiler flags...]
set -eu
oracle=$(cd "$(dirname "$0")" && pwd)
lib="$1/lib/LibAPRS_LoRa"
tree=$1 source=$2 output=$3
shift 3
mapfile -d '' sources < <(find "$lib" -maxdepth 1 -type f -name '*.cpp' ! -name LibAPRS.cpp ! -name RadioHal.cpp ! -name KISS.cpp -print0 | sort -z)
"${CXX:-g++}" -std=gnu++17 -O1 -g -funsigned-char -w -fsanitize=address,undefined -fno-sanitize-recover=all "$@" \
    -I "$oracle" -I "$oracle/mock" -I "$lib" -I "$tree/include" \
    "$source" "$oracle/fake_hal.cpp" "${sources[@]}" "$lib/CRC-CCIT.c" -o "$output"
