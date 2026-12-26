#!/usr/bin/env bash
# Replays the radio scenarios against a fake HAL and compares every trace with
# the goldens. They were recorded before the split of LibAPRS.cpp;
# a later commit that changes a golden explains each line.
# Usage: run.sh [tree] [output-dir]. Without an output dir a temp dir is used.
set -eu
cd "$(dirname "$0")"
here=$PWD
tree=$(realpath "${1:-../..}")
if [ -n "${2:-}" ]; then mkdir -p "$2"; out=$(realpath "$2"); else out=$(mktemp -d); trap 'rm -rf "$out"' EXIT; fi
lib="$tree/lib/LibAPRS_LoRa"
. ./sources.sh
cases="lora-ax25 lora-text lora-fixed g3ruh-fixed g3ruh-fifo g3ruh-sx126x gfsk-fixed gfsk-fifo gfsk-sx126x ais ais-fixed cadence init-fail"
for variant in single dual one_watt; do
    flags="-DOWN_BOARD -DFW_BOARD=own_board"
    if [ "$variant" = dual ]; then flags="-DOWN_BOARD -DFW_BOARD=own_board -DRF2"; fi
    if [ "$variant" = one_watt ]; then flags="-DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DCONFIG_IDF_TARGET_ESP32S3=1"; fi
    # shellcheck disable=SC2086
    "${CXX:-g++}" -std=gnu++17 -O2 -funsigned-char -w ${ORACLE_CXXFLAGS:-} $flags -I "$here/mock" -I "$lib" -I "$tree/include" -I "$tree/src" \
        "$here/oracle.cpp" "$tree/src/radio/chip_settings.cpp" "$here/library.cpp" "$here/fake_hal.cpp" "${sources[@]}" "$lib/CRC-CCIT.c" -o "$out/$variant"
    timeout 60 "$out/$variant" gfsk-crc >/dev/null
    if [ "$variant" = dual ]; then
        timeout 60 "$out/$variant" fsk-roundtrip >/dev/null
        timeout 60 "$out/$variant" fsk-limits >/dev/null
        timeout 60 "$out/$variant" fsk-truncate >/dev/null
    fi
    extra=
    if [ "$variant" = dual ]; then extra="async fixed-fail fifo-takeover mixed"; fi
    # The largest trace has less than 100 KB.
    for case in $cases $extra; do
        (ulimit -f 20480; timeout 60 "$out/$variant" "$case" >"$out/$variant-$case.trace") || { echo "FAIL $variant $case"; exit 1; }
    done
done
failed=0
for trace in golden/*.trace; do
    name=$(basename "$trace")
    if ! diff -u "$trace" "$out/$name"; then failed=1; fi
done
for trace in "$out"/*.trace; do
    name=$(basename "$trace")
    if [ ! -e "golden/$name" ]; then printf 'Unexpected trace: %s\n' "$name"; failed=1; fi
done
if [ "$failed" -ne 0 ]; then echo "Radio oracle FAILED"; exit 1; fi
printf 'Radio oracle passed: %s matching traces\n' "$(find golden -maxdepth 1 -name '*.trace' | wc -l)"
