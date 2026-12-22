#!/bin/sh
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
touch "$tmp/FS.h"
flags="-std=c++17 -O1 -g -I../config -I$tmp -isystem $json -I../../include -I../../src -DRF2 -DBLUETOOTH -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DPPPOS"
"${CXX:-c++}" $flags -w -c ../../src/config/file.cpp -o "$tmp/config.o"
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-invalid-offsetof -c ../../src/config/json_fields.cpp -o "$tmp/json.o"
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-maybe-uninitialized -fsanitize=address,undefined \
    ../../src/config/sensor_units.cpp ../../src/settings/*.cpp test.cpp "$tmp/config.o" "$tmp/json.o" -o "$tmp/test"
"$tmp/test"
