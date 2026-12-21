#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for std in c++17 c++20; do
        for target in old_dual old_c6 new_c6 new_single; do
            case "$target" in
                old_dual) flags="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -DSOC_I2C_SUPPORTED=1 -DTEST_CONTROLLERS=2" ;;
                old_c6) flags="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=1 -DSOC_I2C_SUPPORTED=1 -DTEST_CONTROLLERS=1 -DCONFIG_IDF_TARGET_ESP32C6=1" ;;
                new_c6) flags="-DESP_IDF_VERSION=50500 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=1 -DSOC_I2C_SUPPORTED=1 -DTEST_CONTROLLERS=2 -DCONFIG_IDF_TARGET_ESP32C6=1" ;;
                new_single) flags="-DESP_IDF_VERSION=50500 -DSOC_I2C_NUM=1 -DSOC_HP_I2C_NUM=1 -DSOC_I2C_SUPPORTED=1 -DTEST_CONTROLLERS=1" ;;
            esac
            "$cxx" -std="$std" -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror $flags \
                -Imock -I../i2c_owner/mock -I../../include test.cpp \
                ../../src/bus/i2c.cpp ../../src/bus/i2c_lifecycle.cpp ../../src/bus/i2c_device.cpp \
                -o "$tmp/check"
            "$tmp/check"
            printf '%s %s %s: passed\n' "$cxx" "$std" "$target"
        done
    done
done
