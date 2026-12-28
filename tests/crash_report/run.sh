#!/bin/sh
# The words about a kept crash, for both kinds of processor. Usage: run.sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for riscv in 0 1; do
    "${CXX:-g++}" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -DCONFIG_IDF_TARGET_ARCH_RISCV=$riscv \
        -Imock -I../../include test.cpp ../../src/app/crash_report.cpp -o "$tmp/test"
    "$tmp/test"
done
