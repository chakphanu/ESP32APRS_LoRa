#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for target in plain generic tft supreme bpf ttgo naws ht c3 buoy; do
        case "$target" in
            plain) flags="-DTEST_PMU=-1 -DOWN_BOARD" ;;
            generic) flags="-DTEST_PMU=-1 -DOWN_BOARD -DOLED" ;;
            tft) flags="-DTEST_PMU=-1 -DOWN_BOARD -DST7735_160x80" ;;
            supreme) flags="-DTEST_PMU=1 -DT_BEAM_S3_SUPREME -DOLED" ;;
            bpf) flags="-DTEST_PMU=0 -DT_BEAM_S3_BPF -DOLED" ;;
            ttgo) flags="-DTEST_PMU=1 -DTTGO_T_Beam_V1_2 -DOLED" ;;
            naws) flags="-DTEST_PMU=0 -DNAWS4" ;;
            ht) flags="-DTEST_PMU=-1 -DOLED -DAPRS_LORA_HT" ;;
            c3) flags="-DTEST_PMU=-1 -DOWN_BOARD -DOLED -DTEST_SINGLE" ;;
            buoy) flags="-DTEST_PMU=-1 -DBUOY -DHT_CT62" ;;
        esac
        "$cxx" -std=c++17 -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror -I../../include $flags \
            test.cpp ../../src/board/i2c_recovery.cpp -o "$tmp/check"
        for scenario in healthy unapproved fault fault_busy unknown episodes wake wake_fault parked verify_busy devices pin rail retry; do
            "$tmp/check" "$scenario"
        done
        printf '%s %s: passed\n' "$cxx" "$target"
    done
done
