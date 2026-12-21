#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for std in c++17 c++20; do
        for target in ESP32 ESP32S3 ESP32C3 ESP32C6; do
            "$cxx" -std="$std" -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror \
                -DCONFIG_IDF_TARGET_"$target"=1 -Imock -I../../src/board test.cpp \
                ../../src/board/adc_driver.cpp -o "$tmp/check"
            "$tmp/check" mapping
            "$tmp/check" reuse
            "$tmp/check" retry
            "$tmp/check" direct
            if [ "$target" = ESP32 ]; then
                "$tmp/check" efuse
            fi
            printf '%s %s %s: passed\n' "$cxx" "$std" "$target"
        done
    done
done
