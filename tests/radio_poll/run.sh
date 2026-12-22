#!/usr/bin/env bash
# Assertions on APRS_poll that the golden traces of tests/radio_oracle do not
# cover. Shares the fixture of the oracle and builds the same three variants.
# Usage: run.sh [tree]. Prints every failed case; the traces go to a log.
set -eu
cd "$(dirname "$0")"
oracle=$PWD/../radio_oracle
tree=$(realpath "${1:-../..}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib="$tree/lib/LibAPRS_LoRa"
mapfile -d '' sources < <(find "$lib" -maxdepth 1 -type f -name '*.cpp' ! -name LibAPRS.cpp ! -name RadioHal.cpp ! -name KISS.cpp -print0 | sort -z)
failed=0
for variant in single dual one_watt; do
    flags=
    if [ "$variant" = dual ]; then flags=-DRF2; fi
    if [ "$variant" = one_watt ]; then flags="-DT_BEAM_S3_1W -DCONFIG_IDF_TARGET_ESP32S3=1"; fi
    # shellcheck disable=SC2086
    "${CXX:-g++}" -std=gnu++17 -O1 -g -funsigned-char -w -fsanitize=address,undefined -fno-sanitize-recover=all $flags \
        -I "$oracle" -I "$oracle/mock" -I "$lib" -I "$tree/include" \
        test.cpp "$oracle/library.cpp" "$oracle/fake_hal.cpp" "${sources[@]}" "$lib/CRC-CCIT.c" -o "$tmp/$variant"
    # One process per case: the library keeps its state in statics.
    for case in $("$tmp/$variant"); do
        if ! "$tmp/$variant" "$case" >"$tmp/trace" 2>"$tmp/errors"; then
            echo "FAIL $variant $case: $(grep -m1 -E 'Assertion|ERROR|runtime error' "$tmp/errors" || tail -1 "$tmp/errors")"
            failed=1
        fi
    done
done
if [ "$failed" -ne 0 ]; then echo "Radio poll FAILED"; exit 1; fi
echo "Radio poll passed"
