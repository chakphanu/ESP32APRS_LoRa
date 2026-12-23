#!/bin/sh
set -eu
cd "$(dirname "$0")"
vendor=${1:-../../.pio/libdeps/t_beam_s3_1w/Adafruit CCS811 Library}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
"${CXX:-c++}" -std=c++17 -Os -DARDUINO=10819 -ffunction-sections -fdata-sections \
    -Imock -I../../include -I../../src -I../../src/sensors/i2c -I"$tmp" -I"$vendor" \
    test.cpp ../../src/sensors/i2c/ccs811.cpp "$vendor/Adafruit_CCS811.cpp" \
    -Wl,--gc-sections -o "$tmp/test"
"$tmp/test"
