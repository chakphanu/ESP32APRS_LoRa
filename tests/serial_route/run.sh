#!/bin/sh
set -eu
cd "$(dirname "$0")"

for cxx in "${GXX:-g++}" "${CLANGXX:-clang++}"; do
    for standard in c++17 c++20; do
        "$cxx" -std="$standard" -Wall -Wextra -Werror -pedantic -I../../include -fsyntax-only test.cpp
        for version in 0x030103 0x030306; do
            for counts in '2 2' '3 3' '3 2'; do
                set -- $counts
                total=$1
                hp=$2
                serial2=0
                if [ "$hp" = 3 ] || { [ "$total" = 3 ] && [ "$version" = 0x030306 ]; }; then
                    serial2=1
                fi
                for mode in 0 1; do
                    for cdc in undefined 0 1; do
                        if [ "$cdc" = undefined ]; then
                            cdc_flag=-UARDUINO_USB_CDC_ON_BOOT
                            expect_cdc=0
                        else
                            cdc_flag=-DARDUINO_USB_CDC_ON_BOOT=$cdc
                            expect_cdc=$cdc
                        fi
                        "$cxx" -std="$standard" -Wall -Wextra -Werror -pedantic \
                            -Imock -I../../include -fsyntax-only target.cpp \
                            -DESP_ARDUINO_VERSION="$version" -DSOC_UART_NUM="$total" -DSOC_UART_HP_NUM="$hp" \
                            -DARDUINO_USB_MODE="$mode" "$cdc_flag" -DEXPECT_CDC="$expect_cdc" -DEXPECT_SERIAL2="$serial2"
                    done
                done
            done
        done
        printf '%s %s serial route cases passed\n' "$cxx" "$standard"
    done
done
