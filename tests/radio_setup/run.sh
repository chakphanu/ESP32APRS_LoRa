#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for radios in "" -DRF2; do
    "${CXX:-c++}" -std=c++17 -O1 -g -pthread -fsanitize=address,undefined -Wall -Wextra -Werror $radios \
        -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -Imock -I../config_save/adapter -I../../include -I../../src -I../../src/config -I../../lib/LibAPRS_LoRa \
        test.cpp ../../src/radio/poll.cpp ../../src/radio/setup.cpp ../../src/radio/hooks.cpp \
        ../../src/config/persistence.cpp ../../src/config/serial_settings.cpp -o "$tmp/test"
    "$tmp/test"
done
