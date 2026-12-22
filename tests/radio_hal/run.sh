#!/bin/sh
set -eu
cd "$(dirname "$0")"
exe=$(mktemp)
trap 'rm -f "$exe"' EXIT
for board in "" -DT_BEAM_S3_1W; do
    "${CXX:-c++}" -std=gnu++17 -O2 $board -I. -I../../lib/LibAPRS_LoRa test.cpp -o "$exe"
    "$exe"
done
