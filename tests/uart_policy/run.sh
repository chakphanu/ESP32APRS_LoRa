#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for cxx in "${GXX:-g++}" "${CLANGXX:-clang++}"; do
    for standard in c++17 c++20; do
        "$cxx" -std="$standard" -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror -pedantic \
            -I../../include -I../../src/bus test.cpp ../../src/bus/uart_policy.cpp -o "$tmp/check"
        printf '%s %s: ' "$cxx" "$standard"
        "$tmp/check"
    done
done
