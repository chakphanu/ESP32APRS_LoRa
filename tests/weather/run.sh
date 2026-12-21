#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
for signedness in -fsigned-char -funsigned-char; do
    "${CXX:-c++}" -std=gnu++17 -Os "$signedness" -DAPRS_TRACE_TEST -I. -I../../include \
        -ffunction-sections -fdata-sections -Wl,--gc-sections \
        test.cpp ../../src/aprs/parse_aprs.cpp ../../src/aprs/telemetry_owner.cpp -o "$tmp/test"
    "$tmp/test"
done
