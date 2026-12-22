#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

for board in generic c3 supreme axp_supreme axp_bpf axp_v12 naws4 one_watt tracker v3gps aprs_ht buoy; do
    case "$board" in
        generic) set -- -DOWN_BOARD -D__XTENSA__ -DSOC_I2C_NUM=2 ;;
        c3) set -- -DCONFIG_IDF_TARGET_ESP32C3 -DSOC_I2C_NUM=1 -DOWN_BOARD ;;
        supreme) set -- -DTTGO_T_Beam_S3_SUPREME_V3 -DOWN_BOARD ;;
        axp_supreme) set -- -DT_BEAM_S3_SUPREME ;;
        axp_bpf) set -- -DT_BEAM_S3_BPF ;;
        axp_v12) set -- -DTTGO_T_Beam_V1_2 ;;
        naws4) set -- -DNAWS4 ;;
        one_watt) set -- -DT_BEAM_S3_1W ;;
        tracker) set -- -DHELTEC_HTIT_TRACKER ;;
        v3gps) set -- -DHELTEC_V3_GPS ;;
        aprs_ht) set -- -DAPRS_LORA_HT ;;
        buoy) set -- -DBUOY -DHT_CT62 ;;
    esac
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror "$@" \
        -I../../include -I../../src/sensors ../../src/sensors/binding.cpp ../../src/sensors/modbus/*.cpp ../../src/sensors/core.cpp ../../src/sensors/rows.cpp test.cpp -o "$tmp/test"
    printf '%s: ' "$board"
    "$tmp/test"
done
