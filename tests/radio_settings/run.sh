#!/bin/sh
# Builds src/radio/hooks.cpp with the real settings persistence and the
# FreeRTOS host adapter used by tests/config_save.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/radio_settings.XXXXXX")
trap 'rm -r "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread \
    -I../config_save/adapter -I../../include -I../../src -I../../src/config -I../../lib/LibAPRS_LoRa \
    -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 \
    ../../src/radio/hooks.cpp ../../src/radio/chip_settings.cpp ../../src/config/persistence.cpp ../../src/config/serial_settings.cpp \
    test.cpp -o "$tmp/test"
timeout 10s "$tmp/test"
