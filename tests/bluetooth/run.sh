#!/bin/sh
# The Bluetooth port of both kinds of chips with Arduino String and Stream on the host.
set -eu
cd "$(dirname "$0")"
core=${1:-"${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/framework-arduinoespressif32/cores/esp32"}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$core"/WString.cpp "$core"/WString.h "$core"/stdlib_noniso.h "$core"/stdlib_noniso.c \
    "$core"/Stream.cpp "$core"/Stream.h "$core"/Print.cpp "$core"/Print.h "$core"/Printable.h \
    "$core"/esp_arduino_version.h "$tmp/"
printf '#define memcpy_P memcpy\n#define PSTR(x) x\n' > "$tmp/pgmspace.h"
printf '#define log_e(...) ((void)0)\n#define log_w(...) ((void)0)\n' > "$tmp/esp32-hal-log.h"
touch "$tmp/esp_system.h"
"${CC:-cc}" -std=gnu11 -Os -I"$tmp" -c "$tmp/stdlib_noniso.c" -o "$tmp/noniso.o"
for chip in -DCONFIG_IDF_TARGET_ESP32 -DCONFIG_IDF_TARGET_ESP32S3; do
    "${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -DBLUETOOTH -DSOC_UART_NUM=2 -DSOC_UART_HP_NUM=2 -DSOC_I2C_NUM=1 -DportTICK_PERIOD_MS=1 $chip \
        -Imock -I../serial/mock -I"$tmp" -I../../include -I../../lib/LibAPRS_LoRa \
        test.cpp ../../src/commands/bt.cpp ../../src/aprs/telemetry_owner.cpp "$tmp/WString.cpp" "$tmp/Stream.cpp" "$tmp/Print.cpp" "$tmp/noniso.o" -o "$tmp/test"
    "$tmp/test"
done
