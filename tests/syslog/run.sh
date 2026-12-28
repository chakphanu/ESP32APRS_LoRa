#!/bin/sh
# The log history, the format and the real sender, which talks to a socket on loopback.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for sanitizer in address,undefined thread; do
        "$cxx" -std=gnu++17 -O1 -g -Wall -Wextra -Werror -fsanitize="$sanitizer" -fno-sanitize-recover=all -pthread \
            -DSYSLOG -Wl,--wrap=gettimeofday -Itests/syslog/mock -Iinclude -Isrc/app -Isrc/network \
            src/app/log_lines.cpp src/network/syslog.cpp src/network/syslog_format.cpp tests/syslog/test.cpp tests/memory_ledger/stub.cpp -o "$tmp/test"
        "$tmp/test"
        "$tmp/test" off
        "$tmp/test" late
        "$tmp/test" late page
    done
done
