#!/bin/sh
set -eu
cd "$(dirname "$0")"
exe=$(mktemp)
trap 'rm -f "$exe"' EXIT
for board in "-DOWN_BOARD -DFW_BOARD=own_board" "-DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w"; do
    "${CXX:-c++}" -std=gnu++17 -O2 $board -I. -I../../include -I../../lib/LibAPRS_LoRa test.cpp -o "$exe"
    "$exe"
done
