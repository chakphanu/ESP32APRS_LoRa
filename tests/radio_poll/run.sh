#!/usr/bin/env bash
# Assertions on APRS_poll that the golden traces of tests/radio_oracle do not
# cover. Shares the fixture of the oracle and builds the same three variants.
# Usage: run.sh [tree]. Prints every failed case. The traces are not kept: one of
# them has millions of lines.
set -eu
cd "$(dirname "$0")"
oracle=$PWD/../radio_oracle
tree=$(realpath "${1:-../..}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib="$tree/lib/LibAPRS_LoRa"
. "$oracle/sources.sh"
failed=0
for variant in single dual one_watt; do
    flags="-DOWN_BOARD -DFW_BOARD=own_board"
    if [ "$variant" = dual ]; then flags="-DOWN_BOARD -DFW_BOARD=own_board -DRF2 -DCONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND=1 -Imock"; fi
    if [ "$variant" = one_watt ]; then flags="-DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DCONFIG_IDF_TARGET_ESP32S3=1"; fi
    # shellcheck disable=SC2086
    "${CXX:-g++}" -std=gnu++17 -O1 -g -funsigned-char -w -fsanitize=address,undefined -fno-sanitize-recover=all $flags \
        -I "$oracle" -I "$oracle/mock" -I "$lib" -I "$tree/include" -I "$tree/src" \
        test.cpp "$tree/src/radio/chip_settings.cpp" "$oracle/library.cpp" "$oracle/fake_hal.cpp" "${sources[@]}" "$lib/CRC-CCIT.c" -o "$tmp/$variant"
    # One process per case: the library keeps its state in statics.
    for case in $("$tmp/$variant"); do
        if ! timeout 120 "$tmp/$variant" "$case" >/dev/null 2>"$tmp/errors"; then
            echo "FAIL $variant $case: $(grep -m1 -E 'Assertion|ERROR|runtime error' "$tmp/errors" || echo "ended without a message, or ran for 120 s")"
            failed=1
        fi
    done
done
if [ "$failed" -ne 0 ]; then echo "Radio poll FAILED"; exit 1; fi
echo "Radio poll passed"
