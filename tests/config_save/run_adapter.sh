#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d /tmp/config_persistence.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
cp ../../include/config.h ../../include/sensor.h "$tmp/"
touch "$tmp/main.h"
for uart in 2 3; do
    psram=""
    if [ "$uart" = 3 ]; then
        psram="-DBOARD_HAS_PSRAM"
    fi
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread -Iadapter -I"$tmp" -I../../include -I../../src/config \
        -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 -DPPPOS $psram \
        ../../src/config/persistence.cpp adapter/test.cpp -o "$tmp/test"
    for mode in success fallback no_slot no_mutex no_completion; do
        timeout 10s "$tmp/test" "$mode"
    done
done
