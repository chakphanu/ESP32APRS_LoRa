#!/bin/sh
# Commands of messages through the real command handler and the real rules of the settings.
set -eu
cd "$(dirname "$0")"
core=${1:-"${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/framework-arduinoespressif32/cores/esp32"}
at=../at_dispatch
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
cp "$core/WString.cpp" "$core/WString.h" "$core/stdlib_noniso.h" "$core/stdlib_noniso.c" "$tmp/"
printf '#define memcpy_P memcpy\n#define PSTR(x) x\n' > "$tmp/pgmspace.h"
printf '#define log_e(...) ((void)0)\n#define log_w(...) ((void)0)\n' > "$tmp/esp32-hal-log.h"
touch "$tmp/esp_system.h"
"${CC:-cc}" -std=gnu11 -Os -I"$tmp" -c "$tmp/stdlib_noniso.c" -o "$tmp/noniso.o"
settings=$(find ../../src/commands -name '*_commands.cpp' ! -name 'log_*')
for features in '-DOLED -DCONFIG_IDF_TARGET_ESP32' '-DRF2 -DBLUETOOTH -DPPPOS -DMQTT -DST7735_160x80 -DCONFIG_IDF_TARGET_ESP32S3'; do
    "${CXX:-c++}" -std=gnu++17 -O1 -w -DOWN_BOARD -DFW_BOARD=own_board $features -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DTEST_FACTORY_CONFIG=1 \
        -DARDUINO=10819 -DESP_IDF_VERSION=50302 -DBOOT_PIN=0 -I$at -I"$tmp" -I../../src/commands -I../../src/messaging \
        -I../../src -idirafter ../../include -idirafter ../../lib/LibAPRS_LoRa test.cpp ../../src/commands/at_command.cpp $settings \
        ../../src/messaging/signed_commands.cpp ../../src/messaging/signed_batch.cpp ../../src/messaging/lms.cpp ../signed_at/sha256.cpp \
        ../../src/config/groups.cpp ../../src/settings/*.cpp "$tmp/WString.cpp" "$tmp/noniso.o" -o "$tmp/check"
    "$tmp/check"
done
