#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/tsens-owner.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for profile in s3 c3 classic unsupported no_mutex no_static; do
        case "$profile" in
            s3) flags="-DCONFIG_IDF_TARGET_ESP32S3=1 -DSOC_TEMP_SENSOR_SUPPORTED=1";;
            c3) flags="-DCONFIG_IDF_TARGET_ESP32C3=1 -DSOC_TEMP_SENSOR_SUPPORTED=1";;
            classic) flags="-DCONFIG_IDF_TARGET_ESP32=1";;
            unsupported) flags="";;
            no_mutex) flags="-DSOC_TEMP_SENSOR_SUPPORTED=1 -DconfigUSE_MUTEXES=0";;
            no_static) flags="-DSOC_TEMP_SENSOR_SUPPORTED=1 -DconfigSUPPORT_STATIC_ALLOCATION=0";;
        esac
        # shellcheck disable=SC2086
        "$cxx" -std=c++17 -Os -Wall -Wextra -Werror -pthread \
            $flags -Imock -I../../include test.cpp ../../src/board/tsens.cpp \
            -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o "$tmp/test"
        timeout 10 "$tmp/test"
        printf '%s %s: passed\n' "$cxx" "$profile"
    done
done
