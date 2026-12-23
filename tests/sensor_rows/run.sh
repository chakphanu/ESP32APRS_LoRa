#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

sh adapter_fixture.sh adapter.cpp
sh adapter_fixture.sh adapter.cpp clock

root=$(realpath ../..)
python3 -B "$root/tools/product_sensors.py" "$tmp" bme280
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -D__XTENSA__ -DSOC_I2C_NUM=2 -DOWN_BOARD -DFW_BOARD=own_board \
    -DSENSOR_TEST_ADAPTER_CLOCK -DSENSOR_TEST_PULSE_LOCK -pthread \
    -I../sensor_inputs/mock -I../i2c_device/mock -I"$root/include" -I"$root/src" -I"$tmp" \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    "$root/src/sensors/sensor.cpp" "$root/src/sensors/binding.cpp" "$root/src/sensors/core.cpp" \
    "$root/src/sensors/rows.cpp" "$root/src/sensors/i2c/adapter.cpp" "$root/src/sensors/i2c/addressed.cpp" \
    "$root/src/sensors/i2c/bme280.cpp" "$root/src/bus/i2c_device.cpp" hal.cpp selection.cpp -o "$tmp/selection"
"$tmp/selection"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Os -I../../include \
    ../../src/sensors/rows.cpp test.cpp -o "$tmp/test"
"$tmp/test"
