#!/bin/sh
# Exercise the production task with Arduino String and Stream on the host.
set -eu
cd "$(dirname "$0")"
core=${1:-"${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/framework-arduinoespressif32/cores/esp32"}
serial_source=${2:-../../src/commands/serial.cpp}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$core"/WString.cpp "$core"/WString.h "$core"/stdlib_noniso.h "$core"/stdlib_noniso.c \
    "$core"/Stream.cpp "$core"/Stream.h "$core"/Print.cpp "$core"/Print.h "$core"/Printable.h \
    "$core"/esp_arduino_version.h "$tmp/"
printf '#define memcpy_P memcpy\n#define PSTR(x) x\n' > "$tmp/pgmspace.h"
printf '#define log_e(...) ((void)0)\n#define log_w(...) ((void)0)\n' > "$tmp/esp32-hal-log.h"
touch "$tmp/esp_system.h"
"${CC:-cc}" -std=gnu11 -Os -I"$tmp" -c "$tmp/stdlib_noniso.c" -o "$tmp/noniso.o"
for uart_count in 2 3; do
    for mode in 0 1; do
        for cdc in 0 1; do
            "${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -DSOC_UART_NUM="$uart_count" -DSOC_UART_HP_NUM="$uart_count" \
                -DARDUINO_USB_MODE="$mode" -DARDUINO_USB_CDC_ON_BOOT="$cdc" \
                -Imock -I"$tmp" -I../../include -I../../lib/LibAPRS_LoRa \
                test.cpp "$serial_source" ../../src/app/power_status.cpp ../../src/aprs/packet_type.cpp ../../src/aprs/telemetry_owner.cpp \
                "$tmp/WString.cpp" "$tmp/Stream.cpp" "$tmp/Print.cpp" "$tmp/noniso.o" -o "$tmp/test"
            "$tmp/test"
        done
    done
done
