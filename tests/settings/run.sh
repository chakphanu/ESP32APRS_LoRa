#!/bin/sh
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
touch "$tmp/FS.h"
flags="-std=c++17 -O1 -g -I../config -I$tmp -isystem $json -I../../include -DRF2 -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DPPPOS"
"${CXX:-c++}" $flags -w -c ../../src/config/config.cpp -o "$tmp/config.o"
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-maybe-uninitialized -fsanitize=address,undefined \
    ../../src/settings/schema.cpp ../../src/settings/radio.cpp ../../src/settings/server.cpp test.cpp "$tmp/config.o" -o "$tmp/test"
"$tmp/test"
