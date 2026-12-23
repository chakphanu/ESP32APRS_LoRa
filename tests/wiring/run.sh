#!/bin/sh
# Which pins belong to the board, and when a device counts as wired in another way.
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
touch "$tmp/FS.h"
for board in "-DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DCONFIG_IDF_TARGET_ESP32S3=1 -DWIRED=16" "-DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2 -DWIRED=14" "-DHT_CT62 -DFW_BOARD=ht_ct62 -DCONFIG_IDF_TARGET_ESP32C3=1 -DWIRED=10" "-DHT_CT62 -DFW_BOARD=ht_ct62 -DBUOY -DCONFIG_IDF_TARGET_ESP32C3=1 -DWIRED=0" "-DNAWS4 -DFW_BOARD=naws4 -DCONFIG_IDF_TARGET_ESP32S3=1 -DWIRED=0" "-DOWN_BOARD -DFW_BOARD=own_board -DWIRED=0"; do
    # shellcheck disable=SC2086
    "${CXX:-c++}" -std=c++17 -O1 -w -fsanitize=address,undefined $board -DBOOT_PIN=0 -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 \
        -I../radio_setup/mock -I../config -I"$tmp" -isystem "$json" \
        -I../../include -I../../src -I../../src/config -I../../lib/LibAPRS_LoRa -idirafter ../../lib/TimeLib -include WString.h \
        ../../src/commands/setting_commands.cpp ../../src/config/groups.cpp ../../src/settings/*.cpp \
        ../../src/config/file.cpp ../../src/config/json_fields.cpp ../../src/config/normalize.cpp test.cpp -o "$tmp/test"
    "$tmp/test"
done
