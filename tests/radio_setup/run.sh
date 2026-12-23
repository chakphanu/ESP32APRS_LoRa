#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
for radios in "" -DRF2; do
    flags="-std=c++17 -O1 -g -pthread -fsanitize=address,undefined $radios -DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2
        -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -Imock -I../config_save/adapter -I../../include -I../../src -I$tmp -I../../src/config -I../../lib/LibAPRS_LoRa -idirafter ../../lib/TimeLib"
    # The factory settings with the board mocks of tests/i2c_board. They have sprintf warnings.
    "${CXX:-c++}" -std=c++17 $radios -w -DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2 -DTEST_FACTORY_CONFIG=1 -DARDUINO=10819 -DBOOT_PIN=0 \
        -DESP_IDF_VERSION=50302 -DSOC_I2C_SUPPORTED=1 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -DTEST_CONTROLLERS=2 \
        -DCONFIG_IDF_TARGET_ESP32=1 -I../i2c_board/mock -I../i2c_device/mock -I../i2c_owner/mock \
        -I../../include -I../../src -I../../lib/TimeLib -c ../../src/config/defaults.cpp -o "$tmp/defaults.o"
    "${CXX:-c++}" -std=c++17 $radios -w -DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2 -DTEST_FACTORY_CONFIG=1 -DARDUINO=10819 \
        -I../i2c_board/mock -I../../include -I../../src -c ../../src/config/board_defaults.cpp -o "$tmp/board_defaults.o"
    "${CXX:-c++}" $flags -Wall -Wextra -Werror -include WString.h \
        test.cpp ../../src/radio/poll.cpp ../../src/radio/setup.cpp ../../src/radio/chip_settings.cpp ../../src/radio/hooks.cpp \
        ../../src/commands/setting_commands.cpp ../../src/config/groups.cpp ../../src/settings/*.cpp \
        ../../src/config/persistence.cpp ../../src/config/serial_settings.cpp "$tmp/defaults.o" "$tmp/board_defaults.o" -o "$tmp/test"
    "$tmp/test"
done
# Everything outside this table changes the radio settings without the watcher seeing
# it, or needs a look at how it takes the settings lock.
cd ../..
writers=$(grep -rlE '\bconfig\.rf1?(\.[a-z0-9_]+)? *=[^=]' src lib --include=*.cpp --include=*.h | sort | tr '\n' ' ')
test "$writers" = "src/config/board_defaults.cpp src/config/defaults.cpp src/config/json_fields.cpp " || {
    echo "New writer of the radio settings: $writers"
    exit 1
}
