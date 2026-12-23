#!/bin/sh
set -eu
cd "$(dirname "$0")"
json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
touch "$tmp/FS.h"
flags="-std=c++17 -O1 -g -I../config -I$tmp -isystem $json -I../../include -I../../src -DOWN_BOARD -DFW_BOARD=own_board -DRF2 -DBLUETOOTH -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DPPPOS"
"${CXX:-c++}" $flags -w -c ../../src/config/file.cpp -o "$tmp/config.o"
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-invalid-offsetof -c ../../src/config/json_fields.cpp -o "$tmp/json.o"
"${CXX:-c++}" $flags -Wall -Wextra -Werror -Wno-maybe-uninitialized -fsanitize=address,undefined \
    ../../src/config/normalize.cpp ../../src/settings/*.cpp test.cpp "$tmp/config.o" "$tmp/json.o" -o "$tmp/test"
"$tmp/test"

pins()
{
    needed=$1 maybe=$2
    shift 2
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -I../../include -I../../src "-DPINS=$needed" "-DMAYBE=$maybe" "$@" pins.cpp -o "$tmp/pins"
    "$tmp/pins"
}
esp32=-DCONFIG_IDF_TARGET_ESP32 c3=-DCONFIG_IDF_TARGET_ESP32C3 c6=-DCONFIG_IDF_TARGET_ESP32C6 s3=-DCONFIG_IDF_TARGET_ESP32S3
four=-DCONFIG_ESPTOOLPY_FLASHMODE_QIO psram=-DBOARD_HAS_PSRAM eight=-DCONFIG_SPIRAM_MODE_OCT
none=24,28,29,30,31 # of the ESP32 do not exist
pins 6,7,8,11,$none 16,17 $esp32
pins 6,7,8,9,10,11,$none 16,17 $esp32 $four
pins 6,7,8,11,16,17,$none -1 $esp32 $psram
pins 14,15,16,17 -1 $c3
pins 12,13,14,15,16,17 -1 $c3 $four
pins -1 -1 $c6
none=22,23,24,25
pins $none,27,28,29,30,31,32 -1 $s3
pins $none,26,27,28,29,30,31,32 -1 $s3 $psram
pins $none,26,27,28,29,30,31,32 33,34,35,36,37 $s3 $eight
pins $none,26,27,28,29,30,31,32,33,34,35,36,37 -1 $s3 $psram $eight
echo "Pins of the memory passed"
