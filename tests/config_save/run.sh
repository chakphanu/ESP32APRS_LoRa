#!/bin/sh
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d /tmp/config_save.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
cp ../../include/config.h ../../include/sensor.h "$tmp/"
touch "$tmp/main.h" "$tmp/FS.h"
for uart in 2 3; do
    "${CXX:-c++}" -std=c++17 -Os -DOWN_BOARD -DFW_BOARD=own_board -pthread -I../config -I"$tmp" -I"$json" \
        -I../../include -I../../src -I../../src/config -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 -DPPPOS \
        ../../src/config/file.cpp ../../src/config/json_fields.cpp ../../src/config/normalize.cpp test.cpp -o "$tmp/test"
    "$tmp/test"
done
"${CXX:-c++}" -std=c++17 -O1 -w -DOWN_BOARD -DFW_BOARD=own_board -pthread -Iconversion -Iadapter -I../config -I"$tmp" -I"$json" \
    -I../../include -I../../src -I../../src/config -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DPPPOS \
    ../../src/config/file.cpp ../../src/config/json_fields.cpp ../../src/config/normalize.cpp ../../src/config/persistence.cpp \
    ../../src/config/serial_settings.cpp conversion/test.cpp -o "$tmp/conversion"
"$tmp/conversion"
"${CXX:-c++}" -std=c++17 -O1 -w -DOWN_BOARD -DFW_BOARD=own_board -pthread -Ifaults -I../config -I"$tmp" -I"$json" \
    -I../../include -I../../src -I../../src/config -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DPPPOS \
    ../../src/config/file.cpp ../../src/config/json_fields.cpp ../../src/config/normalize.cpp faults/test.cpp -o "$tmp/faults"
"$tmp/faults"
