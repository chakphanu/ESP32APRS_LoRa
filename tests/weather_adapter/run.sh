#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
for profile in internal psram_dual; do
    flags=""
    if [ "$profile" = psram_dual ]; then
        flags="-DRF2 -DBOARD_HAS_PSRAM -DMQTT"
    fi
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os $flags \
        -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -Imock -I../../include -I../../src -I../../src/weather -I../../src/aprs \
        -Wl,--wrap=time,--wrap=calloc test.cpp ../../src/weather/*.cpp \
        ../../src/aprs/weather_report.cpp ../../src/aprs/path.cpp ../../src/aprs/line.cpp ../../src/aprs/position_text.cpp ../memory_ledger/stub.cpp -o "$tmp/test"
    "$tmp/test"
    echo "Weather adapter $profile passed"
done
