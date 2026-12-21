#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for std in c++17 c++20; do
        "$cxx" -std="$std" -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror \
            -I../../include -I../../src/bus -c ../../src/bus/i2c_lifecycle.cpp -o "$tmp/lifecycle.o"
        # The pure core should have no external calls or dynamic initialization.
        if nm -u "$tmp/lifecycle.o" | grep -q .; then
            nm -u "$tmp/lifecycle.o"
            exit 1
        fi
        if nm "$tmp/lifecycle.o" | grep -q _GLOBAL__sub_I; then
            exit 1
        fi
        "$cxx" -std="$std" -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror \
            -I../../include -I../../src/bus test.cpp "$tmp/lifecycle.o" -o "$tmp/check"
        printf '%s %s: ' "$cxx" "$std"
        "$tmp/check"
    done
done
