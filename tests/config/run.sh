#!/bin/sh
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
touch "$tmp/FS.h"
for header in config sensor weather; do
    printf '#include "%s.h"\n' "$header" | \
        "${CXX:-c++}" -std=c++17 -I. -I../../include -x c++ -fsyntax-only -
done
for uart in 2 3; do
    "${CXX:-c++}" -std=c++17 -Os -I. -I"$tmp" -I"$json" -I../../include -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 -DPPPOS \
        ../../src/config/config.cpp test.cpp -o "$tmp/test"
    "$tmp/test"
done
