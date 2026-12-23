#!/bin/sh
set -eu
cd "$(dirname "$0")"
root=$(realpath ../..)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
ulimit -c 0
failed=0
for board in T_BEAM_S3_1W HELTEC_HTIT_TRACKER HELTEC_V3_GPS APRS_LORA_HT BUOY; do
    case "$board" in
        BUOY) only=full_battery; arch="-DCONFIG_IDF_TARGET_ESP32C3 -DSOC_I2C_NUM=1 -DHT_CT62 -DFW_BOARD=ht_ct62" ;;
        *) only=; arch="-D__XTENSA__ -DSOC_I2C_NUM=2" ;;
    esac
    if [ "$board" != BUOY ]; then
        case "$board" in HELTEC_HTIT_TRACKER) stem=heltec_tracker ;; HELTEC_V3_GPS) stem=heltec_v3 ;; *) stem=$(printf %s "$board" | tr A-Z a-z) ;; esac
        arch="$arch -DFW_BOARD=$stem"
    fi
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror $arch -D"$board" \
        -DSENSOR_TEST_ADAPTER_CLOCK -DSENSOR_TEST_PULSE_LOCK -pthread \
        -ffunction-sections -fdata-sections -Wl,--gc-sections \
        -I../sensor_inputs/mock -I"$root/include" -I"$root/src" -I"$root/src/sensors" -I"$tmp" \
        test.cpp "$root/src/board/battery_state.cpp" "$root/src/board/battery_voltage.cpp" "$root/src/sensors/battery.cpp" \
        "$root/src/sensors/sensor.cpp" "$root/src/sensors/core.cpp" \
        "$root/src/sensors/rows.cpp" "$root/src/sensors/binding.cpp" "$root/src/sensors/modbus/"*.cpp \
        -o "$tmp/test"
    for mode in normal empty recipient_only canceled resolved duplicate partial inflight $only; do
        printf '%s: ' "$board"
        if ! "$tmp/test" "$mode"; then
            failed=1
        fi
    done
done
exit "$failed"
