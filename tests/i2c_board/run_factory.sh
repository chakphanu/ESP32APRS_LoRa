#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0

run_profile() {
    profile=$1
    core=$2
    flags=$3
    shift 3
    case "$core" in
        old_dual) core="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -DTEST_CONTROLLERS=2 -DCONFIG_IDF_TARGET_ESP32=1" ;;
        new_dual) core="-DESP_IDF_VERSION=50500 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -DTEST_CONTROLLERS=2" ;;
        c3) core="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=1 -DSOC_HP_I2C_NUM=1 -DTEST_CONTROLLERS=1" ;;
        c6) core="-DESP_IDF_VERSION=50500 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=1 -DTEST_CONTROLLERS=2 -DCONFIG_IDF_TARGET_ESP32C6=1" ;;
    esac
    common="-std=c++17 -Os -fno-exceptions -fno-rtti -DARDUINO=10819 -DSOC_I2C_SUPPORTED=1 -DTEST_FACTORY_CONFIG=1"
    includes="-Imock -I../i2c_device/mock -I../i2c_owner/mock -I../../include -I../../src -I../../lib/TimeLib"
    # The unmodified factory source has pre-existing sprintf warnings.
    "${CXX:-g++}" $common $core $flags $includes -Wall -Wextra \
        -c ../../src/config/init.cpp -o "$tmp/factory.o"
    "${CXX:-g++}" $common $core $flags $includes -Wall -Wextra -Werror \
        test.cpp ../../src/board/i2c.cpp ../../src/board/boot.cpp \
        ../../src/drivers/pcf85063.cpp ../../src/drivers/ip5306.cpp \
        ../../src/bus/i2c.cpp ../../src/bus/i2c_lifecycle.cpp ../../src/bus/i2c_device.cpp \
        ../../lib/TimeLib/TimeLib.cpp "$tmp/factory.o" -o "$tmp/check"
    "$tmp/check" factory "$@"
    "$tmp/check" factory_radio_off "$@"
    if [ "$profile" = naws4-esp32s3 ]; then
        "$tmp/check" factory_rf1_only "$@"
    fi
    printf '%s: factory and disabled RF passed\n' "$profile"
}

# Expected actual startup pin pairs (primary SDA/SCL, secondary SDA/SCL).
# -1/-1 means the controller must remain stopped.
run_profile lora-tracker c3 "-DLORA_TRACKER -DPPPOS" -1 -1 -1 -1
run_profile ht-ct62 c3 "-DHT_CT62 -DPPPOS" -1 -1 -1 -1
run_profile esp32c3-mini c3 "-DESP32C3_MINI -DOLED" 5 6 -1 -1
run_profile esp32-c6-devkit c6 "-DHT_CT62 -DOLED -DSH1106" -1 -1 -1 -1
run_profile ttgo-t1 old_dual "-DTTGO_T1 -DDMD" 22 21 -1 -1
run_profile ttgo-lora32-v1 old_dual "-DTTGO_LORA32_V1 -DOLED" 4 15 -1 -1
run_profile ttgo-lora32-v1_6 old_dual "-DTTGO_LORA32_V1_6 -DOLED" 21 22 -1 -1
run_profile ttgo-lora32-v21 old_dual "-DTTGO_LORA32_V21 -DOLED" 21 22 -1 -1
run_profile ttgo-t-beam-v1_2 old_dual "-DTTGO_T_Beam_V1_2 -DOLED" 13 14 21 22
run_profile esp32-diy-lora-gps old_dual "-DESP32_DIY_LoRa_GPS -DOLED" 4 15 -1 -1
run_profile ttgo-lora32-v1_8MB new_dual "-DTTGO_LORA32_V1 -DOLED -DBLUETOOTH -DPPPOS -DCONFIG_IDF_TARGET_ESP32=1" 4 15 -1 -1
run_profile esp32-sh1106_8MB new_dual "-DTTGO_LORA32_V1 -DOLED -DSH1106 -DBLUETOOTH -DPPPOS -DCONFIG_IDF_TARGET_ESP32=1" 4 15 -1 -1
run_profile t-beam-s3-supreme new_dual "-DT_BEAM_S3_SUPREME -DOLED -DSH1106 -DBLUETOOTH -DPPPOS" 17 18 42 41
run_profile t-beam-s3-bpf new_dual "-DT_BEAM_S3_BPF -DOLED -DSH1106 -DBLUETOOTH -DPPPOS" 8 9 -1 -1
run_profile t-beam-s3-1w new_dual "-DT_BEAM_S3_1W -DCORE_DEBUG_LEVEL=4 -DARDUINO_USB_CDC_ON_BOOT=1 -DOLED -DSH1106 -DBLUETOOTH -DPPPOS" 8 9 -1 -1
run_profile heltec-v3-gps new_dual "-DHELTEC_V3_GPS -DOLED -DBLUETOOTH -DPPPOS" 17 18 -1 -1
run_profile heltec-htit-tracker new_dual "-DHELTEC_HTIT_TRACKER -DST7735_160x80 -DBLUETOOTH -DPPPOS" -1 -1 -1 -1
run_profile aprs-lora-ht new_dual "-DAPRS_LORA_HT -DCORE_DEBUG_LEVEL=4 -DARDUINO_USB_CDC_ON_BOOT=0 -DIP5306 -DOLED -DSH1106 -DBLUETOOTH -DPPPOS" 21 47 -1 -1
run_profile aprs-lora-dongle new_dual "-DAPRS_LORA_DONGLE -DST7735_160x80 -DBLUETOOTH -DPPPOS" 21 47 -1 -1
run_profile bv5dj-board old_dual "-DBV5DJ_BOARD -DOLED -DSDCARD" 21 22 -1 -1
run_profile naws4-esp32s3 new_dual "-DNAWS4 -DCORE_DEBUG_LEVEL=4 -DARDUINO_USB_CDC_ON_BOOT=0 -DRF2 -DPCF85063 -DPPPOS -DMQTT -DMQTT_MAX_PACKET_SIZE=512" 13 14 21 47
run_profile buoy c3 "-DBUOY -DESP32C3_MINI -DOLED" 5 6 -1 -1
