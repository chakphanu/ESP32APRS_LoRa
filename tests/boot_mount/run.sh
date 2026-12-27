#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++17 -Og -g -fsanitize=address,undefined -DCORE_DEBUG_LEVEL=0 -DBOOT_PIN=0 -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 \
    -Imock -I../config -I../../include -I../../src test.cpp -o "$tmp/test"
ASAN_OPTIONS=detect_stack_use_after_return=1 "$tmp/test"
