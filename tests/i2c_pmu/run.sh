#!/bin/sh
set -eu
cd "$(dirname "$0")"
source=$(realpath "${SOURCE_ROOT:-../..}")
fixture=$PWD
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B "$source/tools/product_sensors.py" "$tmp"
flags="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -DNAWS4 -DFW_BOARD=naws4"
"${CXX:-g++}" -std=c++17 -Os -Wall -Wextra -Werror $flags \
    -Imock -I../i2c_device/mock -I../i2c_owner/mock -I../power_lifecycle/mock -I"$source/include" \
    ../power_lifecycle/board_test.cpp mock_bus.cpp \
    "$source/src/board/power.cpp" "$source/src/board/axp152.cpp" "$source/src/board/pmu_bus.cpp" "$source/src/bus/i2c.cpp" "$source/src/bus/i2c_lifecycle.cpp" \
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
    flags="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -D$board -DFW_BOARD=$(printf %s "$board" | tr A-Z a-z)"
    # Compile the sensor sources against their real public headers. The
    # board power fixture has a minimal sensor.h for lifecycle-only tests.
    mkdir -p "$tmp/sensor"
    (
        cd "$tmp/sensor"
        "${CXX:-g++}" -std=c++17 -Os -Wall -Wextra -Werror $flags -ffunction-sections -fdata-sections \
            -I"$source/include" -I"$source/src" -I"$source/src/sensors" -I"$tmp" -I"$fixture/mock" -I"$fixture/../i2c_device/mock" \
            -I"$fixture/../i2c_owner/mock" -I"$fixture/../power_lifecycle/mock" \
            -c "$fixture/sensor_test.cpp" "$source/src/sensors/sensor.cpp" "$source/src/sensors/i2c/axp2101.cpp" \
            "$source/src/sensors/binding.cpp" "$source/src/sensors/core.cpp" "$source/src/sensors/rows.cpp" \
            "$source/src/sensors/modbus/"*.cpp
    )
    "${CXX:-g++}" -std=c++17 -Os -Wall -Wextra -Werror $flags -ffunction-sections -fdata-sections -Wl,--gc-sections \
        -Imock -I../i2c_device/mock -I../i2c_owner/mock -I../power_lifecycle/mock -I"$source/include" -I"$source/src" -I"$tmp" \
        test.cpp mock_bus.cpp "$source/src/board/battery.cpp" "$source/src/board/battery_voltage.cpp" "$tmp/battery_state.o" "$tmp/sensor/"*.o \
        "$source/src/board/power.cpp" "$source/src/board/axp2101.cpp" "$source/src/board/pmu_rails.cpp" "$source/src/board/pmu_bus.cpp" "$source/src/bus/i2c.cpp" \
        "$source/src/bus/i2c_lifecycle.cpp" "$source/src/bus/i2c_device.cpp" -o "$tmp/pmu"
    "$tmp/pmu"
    "$tmp/pmu" failed_approval
    "$tmp/pmu" missing_chip
    "$tmp/pmu" sensor
done
