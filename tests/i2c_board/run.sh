#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for target in generic generic_sd bpf supreme ttgo naws ht one_w bv5dj c3 old_c6 new_c6; do
        case "$target" in
            generic) board="-DOWN_BOARD -DFW_BOARD=own_board -DOLED" ;;
            generic_sd) board="-DOWN_BOARD -DFW_BOARD=own_board -DOLED -DSDCARD" ;;
            bpf) board="-DT_BEAM_S3_BPF -DFW_BOARD=t_beam_s3_bpf -DOLED" ;;
            supreme) board="-DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme -DOLED" ;;
            ttgo) board="-DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2 -DOLED" ;;
            naws) board="-DNAWS4 -DFW_BOARD=naws4 -DRF2 -DPCF85063" ;;
            ht) board="-DAPRS_LORA_HT -DFW_BOARD=aprs_lora_ht -DOLED" ;;
            one_w) board="-DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DOLED" ;;
            bv5dj) board="-DBV5DJ_BOARD -DFW_BOARD=bv5dj -DOLED" ;;
            c3) board="-DOWN_BOARD -DFW_BOARD=own_board -DOLED" ;;
            old_c6|new_c6) board="-DESP32_C6_DEVKIT -DFW_BOARD=esp32_c6_devkit -DHT_CT62 -DOLED -DCONFIG_IDF_TARGET_ESP32C6=1" ;;
        esac
        case "$target" in
            c3) core="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=1 -DSOC_HP_I2C_NUM=1 -DTEST_CONTROLLERS=1" ;;
            old_c6) core="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=1 -DTEST_CONTROLLERS=1" ;;
            new_c6) core="-DESP_IDF_VERSION=50500 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=1 -DTEST_CONTROLLERS=2" ;;
            *) core="-DESP_IDF_VERSION=50500 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -DTEST_CONTROLLERS=2 -DBOOT_PIN=0" ;;
        esac
        "$cxx" -std=c++17 -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror \
            -DARDUINO=10819 -DSOC_I2C_SUPPORTED=1 $board $core \
            -Imock -I../i2c_device/mock -I../i2c_owner/mock -I../../include -I../../lib/TimeLib \
            test.cpp ../../src/board/bus_pins.cpp ../../src/board/i2c.cpp ../../src/board/boot.cpp \
            ../../src/drivers/pcf85063.cpp ../../src/drivers/ip5306.cpp \
            ../../src/bus/i2c.cpp ../../src/bus/i2c_lifecycle.cpp ../../src/bus/i2c_device.cpp \
            ../../lib/TimeLib/TimeLib.cpp -o "$tmp/check"
        # Link the pure projection independently. Any runtime dependency on
        # the I2C owner or hardware mocks is an undefined symbol.
        "$cxx" -std=c++17 -Os -fno-exceptions -fno-rtti -Wall -Wextra -Werror \
            -ffunction-sections -fdata-sections -Wl,--gc-sections \
            -fsanitize=undefined -fno-sanitize-recover=all \
            -DARDUINO=10819 -DSOC_I2C_SUPPORTED=1 $board $core \
            -Imock -I../i2c_device/mock -I../i2c_owner/mock -I../../include \
            control_projection.cpp ../../src/board/bus_pins.cpp -o "$tmp/project"
        "$tmp/project"
        "$tmp/check" normal
        "$tmp/check" disabled
        "$tmp/check" conflict
        "$tmp/check" begin_failure
        "$tmp/check" no_mutex
        "$tmp/check" reserved
        "$tmp/check" negative
        "$tmp/check" pin_claim
        "$tmp/check" radio_enabled
        "$tmp/check" radio_disabled
        "$tmp/check" configured_controls
        if [ "$target" = generic_sd ]; then
            "$tmp/check" sd_only_i2c
        fi
        if [ "$target" = generic ]; then
            "$tmp/check" boot_power_and_i2c
            "$tmp/check" invalid_configured_pin
        fi
        if [ "$target" = naws ]; then
            "$tmp/check" radio2_spi
        fi
        if [ "$target" = one_w ]; then
            "$tmp/check" one_w_disabled_serial_pins
            "$tmp/check" one_w_analog_conflict 0
            "$tmp/check" one_w_analog_conflict 1
            for controller in 0 1; do
                for pin in 1 3 11 12 13 15 21 38 40 41; do
                    "$tmp/check" one_w_radio_pin "$controller" "$pin" 0
                    "$tmp/check" one_w_radio_pin "$controller" "$pin" 1
                done
                for pin in 4 14; do
                    "$tmp/check" fixed_analog_pin "$controller" "$pin"
                done
                for pin in 0 7 8 9 10 16 17 18; do
                    "$tmp/check" one_w_serial_only_pin "$controller" "$pin"
                done
            done
        fi
        printf '%s %s: passed\n' "$cxx" "$target"
    done
done
