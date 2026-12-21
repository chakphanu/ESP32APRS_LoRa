#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for std in c++17 c++20; do
        "$cxx" -std="$std" -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror \
            -I../../include -I../../src/config test.cpp -o "$tmp/check"
        printf '%s %s: ' "$cxx" "$std"
        "$tmp/check"
    done
done
