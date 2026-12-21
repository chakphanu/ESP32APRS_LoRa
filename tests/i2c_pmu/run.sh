#!/bin/sh
set -eu
cd "$(dirname "$0")"
source=${SOURCE_ROOT:-../..}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
flags="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -DNAWS4 -DST7735_LED_K_Pin=8"
"${CXX:-g++}" -std=c++17 -Os -Wall -Wextra -Werror $flags \
    -Imock -I../i2c_device/mock -I../i2c_owner/mock -I../power_lifecycle/mock -I"$source/include" \
    ../power_lifecycle/board_test.cpp mock_bus.cpp \
    "$source/src/board/power.cpp" "$source/src/board/pmu_bus.cpp" "$source/src/bus/i2c.cpp" "$source/src/bus/i2c_lifecycle.cpp" \
    "$source/src/bus/i2c_device.cpp" -o "$tmp/board"
"$tmp/board"
for test in failed_approval early_recovery preprobe_lost preprobe_recovery \
    afterprobe_lost afterprobe_recovery config_lost config_recovery retry_budget \
    diagnostic_lost diagnostic_recovery poweron_lost poweron_recovery \
    failed_register failed_rail_config failed_rail_poweron; do
    "$tmp/board" "$test"
done
"${CXX:-g++}" -std=c++17 -Os -Wall -Wextra -Werror -I../power_lifecycle/mock -I"$source/include" \
    -c "$source/src/board/battery_state.cpp" -o "$tmp/battery_state.o"
for board in T_BEAM_S3_SUPREME T_BEAM_S3_BPF TTGO_T_Beam_V1_2; do
    flags="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -D$board"
    "${CXX:-g++}" -std=c++17 -Os -Wall -Wextra -Werror $flags \
        -Imock -I../i2c_device/mock -I../i2c_owner/mock -I../power_lifecycle/mock -I"$source/include" \
        test.cpp mock_bus.cpp "$source/src/board/battery.cpp" "$tmp/battery_state.o" \
        "$source/src/board/power.cpp" "$source/src/board/pmu_bus.cpp" "$source/src/bus/i2c.cpp" \
        "$source/src/bus/i2c_lifecycle.cpp" "$source/src/bus/i2c_device.cpp" -o "$tmp/pmu"
    "$tmp/pmu"
    "$tmp/pmu" failed_approval
    "$tmp/pmu" missing_chip
done
"${CXX:-g++}" -std=c++17 -Os -Wall -Wextra -Werror -DTTGO_T_Beam_S3_SUPREME_V3 \
    -I"$source/include" legacy_test.cpp "$source/src/board/pmu_bus.cpp" -o "$tmp/legacy"
"$tmp/legacy"
