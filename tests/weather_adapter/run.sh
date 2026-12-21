#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
for profile in internal psram_dual; do
    flags=""
    if [ "$profile" = psram_dual ]; then
        flags="-DRF2 -DBOARD_HAS_PSRAM"
    fi
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os $flags \
        -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -Imock -I../../include -I../../src/weather \
        -Wl,--wrap=time,--wrap=calloc test.cpp ../../src/weather/*.cpp -o "$tmp/test"
    "$tmp/test"
    echo "Weather adapter $profile passed"
done
