#!/bin/sh
set -eu
cd "$(dirname "$0")"
test_source=$(realpath "$1")
shift
root=$(realpath ../..)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B "$root/tools/product_sensors.py" "$tmp"
"${CXX:-c++}" -std=c++17 -Os -D__XTENSA__ -DSOC_I2C_NUM=2 -DOWN_BOARD -DFW_BOARD=own_board \
    -DSENSOR_TEST_ADAPTER_CLOCK -DSENSOR_TEST_PULSE_LOCK \
    -I../sensor_inputs/mock -I../i2c_device/mock -I"$root/include" -I"$root/src" -I"$tmp" -pthread \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    "$root/src/sensors/sensor.cpp" "$root/src/sensors/adc.cpp" \
    "$root/src/board/battery_state.cpp" "$root/src/board/battery_voltage.cpp" "$root/src/sensors/battery.cpp" "$root/src/sensors/cpu_temperature.cpp" "$root/src/sensors/gnss.cpp" \
    "$root/src/sensors/logic.cpp" "$root/src/sensors/fan.cpp" "$root/src/board/fan_pwm.cpp" "$root/src/sensors/pulse.cpp" "$root/src/sensors/pulse_plan.cpp" "$root/src/sensors/ntc.cpp" \
    "$root/src/sensors/modbus.cpp" "$root/src/sensors/modbus/"*.cpp "$root/src/sensors/i2c/"*.cpp "$root/src/sensors/binding.cpp" \
    "$root/src/sensors/core.cpp" "$root/src/sensors/rows.cpp" \
    "$root/src/bus/i2c_device.cpp" hal.cpp "$test_source" -o "$tmp/test"
"$tmp/test" "$@"
