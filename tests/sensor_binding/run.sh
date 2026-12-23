#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"

for board in generic c3 axp_supreme axp_bpf axp_v12 naws4 one_watt tracker v3gps aprs_ht buoy; do
    case "$board" in
        generic) set -- -DOWN_BOARD -DFW_BOARD=own_board -D__XTENSA__ -DSOC_I2C_NUM=2 ;;
        c3) set -- -DCONFIG_IDF_TARGET_ESP32C3 -DSOC_I2C_NUM=1 -DOWN_BOARD -DFW_BOARD=own_board ;;
        axp_supreme) set -- -DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme ;;
        axp_bpf) set -- -DT_BEAM_S3_BPF -DFW_BOARD=t_beam_s3_bpf ;;
        axp_v12) set -- -DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2 ;;
        naws4) set -- -DNAWS4 -DFW_BOARD=naws4 ;;
        one_watt) set -- -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w ;;
        tracker) set -- -DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker ;;
        v3gps) set -- -DHELTEC_V3_GPS -DFW_BOARD=heltec_v3 ;;
        aprs_ht) set -- -DAPRS_LORA_HT -DFW_BOARD=aprs_lora_ht ;;
        buoy) set -- -DBUOY -DHT_CT62 -DFW_BOARD=ht_ct62 ;;
    esac
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror "$@" \
        -I../../include -I../../src -I../../src/sensors -I"$tmp" ../../src/sensors/binding.cpp ../../src/sensors/modbus/*.cpp ../../src/sensors/core.cpp ../../src/sensors/rows.cpp test.cpp -o "$tmp/test"
    printf '%s: ' "$board"
    "$tmp/test"
done
