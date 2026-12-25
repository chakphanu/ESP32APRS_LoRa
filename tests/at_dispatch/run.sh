#!/bin/sh
# Compile the real command entry point with Arduino String and offline I/O stubs.
set -eu
cd "$(dirname "$0")"
core=${1:-"${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/framework-arduinoespressif32/cores/esp32"}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
# Use the real config headers with the host Arduino stub.
mkdir "$tmp/sensors" "$tmp/commands"
cp ../../include/commands/log_commands.h "$tmp/commands/"
cp ../../include/sensors/data.h ../../include/sensors/fan.h "$tmp/sensors/"
cp ../../include/config.h ../../include/sensor.h ../../include/at_command.h \
    "$core/WString.cpp" "$core/WString.h" "$core/stdlib_noniso.h" "$core/stdlib_noniso.c" "$tmp/"
printf '#define memcpy_P memcpy\n#define PSTR(x) x\n' > "$tmp/pgmspace.h"
printf '#define log_e(...) ((void)0)\n#define log_w(...) ((void)0)\n' > "$tmp/esp32-hal-log.h"
touch "$tmp/esp_system.h"
{
    grep -ohE '"AT\+[A-Z0-9_]+\?"' ../../src/commands/at_command.cpp
    sed -nE 's/^    (SETTING|SECRET|PIN|ROW)\("([A-Z0-9_]+)".*/"AT+\2?"/p; s/^    RADIO(_PIN)?\("([A-Z0-9_]+)".*/"AT+RF_\2?","AT+RF1_\2?"/p' ../../src/commands/setting_commands.cpp
} | sort -u | sed 's/$/,/' > "$tmp/queries.inc"
test "$(wc -l < "$tmp/queries.inc")" -gt 250
"${CC:-cc}" -std=gnu11 -Os -I"$tmp" -c "$tmp/stdlib_noniso.c" -o "$tmp/noniso.o"
for features in '' '-DRF2 -DBLUETOOTH -DPPPOS -DMQTT -DLOG_FILE -DCONFIG_IDF_TARGET_ESP32S3' '-DBLUETOOTH -DCONFIG_IDF_TARGET_ESP32'; do
    "${CXX:-c++}" -std=gnu++17 -Os -DOWN_BOARD -DFW_BOARD=own_board $features -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DARDUINO=10819 \
        -DESP_IDF_VERSION=50302 -I. -I"$tmp" -I../../src/commands \
        -I../log_store/mock -I../realtime -I../../src -idirafter ../../include -idirafter ../../lib/LibAPRS_LoRa \
        test.cpp ../../src/commands/at_command.cpp ../../src/commands/setting_commands.cpp ../../src/commands/radio_commands.cpp \
        ../../src/config/groups.cpp ../../src/settings/*.cpp \
        ../../src/commands/log_commands.cpp ../../src/storage/log_store.cpp ../../src/storage/log_ring.cpp ../memory_ledger/stub.cpp \
        "$tmp/WString.cpp" "$tmp/noniso.o" -o "$tmp/check"
    "$tmp/check"
done
