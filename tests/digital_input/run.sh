#!/bin/sh
set -eu
ulimit -c 0
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/digital-input.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
src=${DIGITAL_INPUT_SOURCE:-../../src/board/digital_input.cpp}
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for version in old new; do
        for single in 0 1; do
            if [ "$version" = old ]; then
                sdk=50302
            else
                sdk=50502
            fi
            "$cxx" -std=c++17 -Os -g -Wall -Wextra -Werror -fno-exceptions -fno-rtti \
                -DCONFIG_FREERTOS_UNICORE="$single" -DMOCK_IDF_VERSION="$sdk" \
                -Imock -I../../include test.cpp "$src" -o "$tmp/test"
            for scenario in admission shared service install-fail pinmode-fail tag-fail tag-clear-fail \
                set-type-fail add-fail disable-fail barrier-fail remove-fail reset-type-fail \
                clear-fail lost-pulse lost-logic lost-during-barrier pending early callbacks \
                service-late rollback-disable-fail rollback-reset-fail rollback-clear-fail \
                retry-generic lost-during-add lost-during-read; do
                "$tmp/test" "$scenario"
            done
            printf '%s %s single=%s: passed\n' "$cxx" "$version" "$single"
        done
    done
done
