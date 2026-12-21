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
                -Imock -I../../include -c ../../src/bus/i2c.cpp -o "$tmp/owner.o"
            if nm "$tmp/owner.o" | grep -Eq "_GLOBAL__sub_I|__cxx_global_var_init"; then
                nm "$tmp/owner.o"
                exit 1
            fi
            "$cxx" -std="$std" -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror $flags \
                -Imock -I../../include test.cpp "$tmp/owner.o" ../../src/bus/i2c_lifecycle.cpp \
                -o "$tmp/check"
            for scenario in normal no_retry_failed no_retry_lost failure external lost overlap disjoint \
                pause_admission pause_busy pause_commit pause_race pause_missing_mutex pause_recovery; do
                "$tmp/check" "$scenario"
            done
            printf '%s %s %s: passed\n' "$cxx" "$std" "$target"
        done
    done
done
