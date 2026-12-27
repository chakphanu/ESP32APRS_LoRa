#!/bin/sh
# The drivers with the real libraries, against register values from the data sheets.
set -eu
cd "$(dirname "$0")"
libs=${1:-../../.pio/libdeps/t_beam_s3_1w}
root=../..
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
"${CXX:-c++}" -std=c++17 -Os -fsanitize=address,undefined -fno-sanitize-recover=all -DOWN_BOARD -DFW_BOARD=own_board -DSOC_I2C_NUM=2 -DARDUINO=10819 -ffunction-sections -fdata-sections \
    -Imock -I../i2c_device/mock -I"$root/include" -I"$root/src" -I"$root/src/sensors" -I"$tmp" -I"$libs/ModbusMaster/src" -I"$libs/Adafruit INA219" -I"$libs/Adafruit BusIO" \
    -I"$libs/Adafruit BME280 Library" -I"$libs/Adafruit Unified Sensor" \
    "$root/src/sensors/i2c/bme280.cpp" "$libs/Adafruit BME280 Library/Adafruit_BME280.cpp" \
    -I"$libs/Adafruit CCS811 Library" \
    "$root/src/sensors/i2c/ccs811.cpp" "$libs/Adafruit CCS811 Library/Adafruit_CCS811.cpp" \
    test.cpp "$root/src/sensors/i2c/ina219.cpp" "$root/src/sensors/modbus.cpp" "$root/src/sensors/modbus/"*.cpp \
    "$root/src/sensors/sensor.cpp" "$root/src/sensors/binding.cpp" "$root/src/sensors/core.cpp" "$root/src/sensors/rows.cpp" "$root/src/bus/i2c_device.cpp" \
    "$libs/ModbusMaster/src/ModbusMaster.cpp" "$libs/Adafruit INA219/Adafruit_INA219.cpp" \
    "$libs/Adafruit BusIO/Adafruit_BusIO_Register.cpp" "$libs/Adafruit BusIO/Adafruit_I2CDevice.cpp" \
    -Wl,--gc-sections -o "$tmp/test"
timeout 60 "$tmp/test"
