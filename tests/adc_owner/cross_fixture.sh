#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/adc-owner-cross.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
src=${ADC_OWNER_SOURCE:-../../src/board/adc.cpp}
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    "$cxx" -std=c++17 -Os -pthread -funsigned-char -Wall -Wextra -Werror -DPPPOS -DOWN_BOARD -DFW_BOARD=own_board \
        -DSOC_UART_NUM=3 -DSOC_UART_HP_NUM=3 -DESP_ARDUINO_VERSION=30306 \
        -DCONFIG_IDF_TARGET_ESP32S3=1 -DARDUINO_USB_MODE=1 -DARDUINO_USB_CDC_ON_BOOT=1 \
        -Icross_mock -Imock -I../uart_owner/mock -I../adc_driver/mock -I../../include \
        -I../../src/bus -I../../src/board cross.cpp ../../src/bus/uart.cpp \
        ../../src/bus/uart_policy.cpp "$src" -o "$tmp/test"
    "$tmp/test"
    "$tmp/test" early
    printf '%s ADC/GNSS handoff passed\n' "$cxx"
done
