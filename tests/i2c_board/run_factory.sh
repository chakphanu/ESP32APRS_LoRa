#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ulimit -c 0

check_factory() {
    scenario=$1
    shift
    actual=$("$tmp/check" "$scenario" "$@")
    expected=$(awk -v board="$profile" -v mode="$scenario" \
        '$1 == board && $2 == mode { print $3, $4, $5 }' factory_masks.txt)
    if [ "$actual" != "$expected" ]; then
        printf '%s %s: expected %s, got %s\n' "$profile" "$scenario" "$expected" "$actual" >&2
        exit 1
    fi
}

run_profile() {
    profile=$1
    core=$2
    flags=$3
    shift 3
    case "$core" in
        old_dual) core="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -DTEST_CONTROLLERS=2 -DCONFIG_IDF_TARGET_ESP32=1 -DBOOT_PIN=0" ;;
        new_dual) core="-DESP_IDF_VERSION=50500 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=2 -DTEST_CONTROLLERS=2 -DBOOT_PIN=0" ;;
        c3) core="-DESP_IDF_VERSION=50302 -DSOC_I2C_NUM=1 -DSOC_HP_I2C_NUM=1 -DTEST_CONTROLLERS=1 -DCONFIG_IDF_TARGET_ESP32C3=1" ;;
        c6) core="-DESP_IDF_VERSION=50500 -DSOC_I2C_NUM=2 -DSOC_HP_I2C_NUM=1 -DTEST_CONTROLLERS=2 -DCONFIG_IDF_TARGET_ESP32C6=1" ;;
    esac
    common="-std=c++17 -Os -fno-exceptions -fno-rtti -DARDUINO=10819 -DSOC_I2C_SUPPORTED=1 -DTEST_FACTORY_CONFIG=1"
    includes="-Imock -I../i2c_device/mock -I../i2c_owner/mock -I../../include -I../../src -I../../lib/TimeLib"
    for part in defaults board_defaults; do
        "${CXX:-g++}" $common $core $flags $includes -Wall -Wextra -Werror -c "../../src/config/$part.cpp" -o "$tmp/$part.o"
    done
    "${CXX:-g++}" $common $core $flags $includes -Wall -Wextra -Werror \
        test.cpp ../../src/board/bus_pins.cpp ../../src/board/i2c.cpp ../../src/board/boot.cpp \
        ../../src/drivers/pcf85063.cpp ../../src/drivers/ip5306.cpp \
        ../../src/bus/i2c.cpp ../../src/bus/i2c_lifecycle.cpp ../../src/bus/i2c_device.cpp \
        ../../lib/TimeLib/TimeLib.cpp "$tmp/defaults.o" "$tmp/board_defaults.o" -o "$tmp/check"
    check_factory factory "$@"
    check_factory factory_radio_off "$@"
    if [ "$profile" = naws4-esp32s3 ]; then
        check_factory factory_rf1_only "$@"
    fi
    case "$profile" in
        t-beam-s3-1w) fixed="4 14" ;;
        heltec-v3-gps) fixed="1 37"; "$tmp/check" gate_conflict 37 ;;
        heltec-htit-tracker) fixed="1 2"; "$tmp/check" gate_conflict 2 ;;
        aprs-lora-ht) fixed="3" ;;
        buoy|buoy-ht-ct62|buoy-lora-tracker) fixed="0" ;;
        *) fixed="" ;;
    esac
    for pin in $fixed; do
        "$tmp/check" fixed_analog_pin 0 "$pin"
        case "$core" in
            *-DTEST_CONTROLLERS=2*) "$tmp/check" fixed_analog_pin 1 "$pin" ;;
        esac
    done
    printf '%s: factory and disabled RF passed\n' "$profile"
}

# Expected actual startup pin pairs (primary SDA/SCL, secondary SDA/SCL).
# -1/-1 means the controller must remain stopped.
run_profile lora-tracker c3 "-DLORA_TRACKER -DFW_BOARD=lora_tracker -DPPPOS -DSTRIP_PIN=1" -1 -1 -1 -1
run_profile ht-ct62 c3 "-DHT_CT62 -DFW_BOARD=ht_ct62 -DPPPOS" -1 -1 -1 -1
run_profile esp32c3-mini c3 "-DESP32C3_MINI -DFW_BOARD=esp32c3_mini -DOLED" 5 6 -1 -1
run_profile esp32-c6-devkit c6 "-DESP32_C6_DEVKIT -DFW_BOARD=esp32_c6_devkit -DHT_CT62 -DOLED -DSH1106" -1 -1 -1 -1
run_profile ttgo-t1 old_dual "-DTTGO_T1 -DFW_BOARD=ttgo_t1 -DDMD" 22 21 -1 -1
run_profile ttgo-lora32-v1 old_dual "-DTTGO_LORA32_V1 -DFW_BOARD=ttgo_lora32_v1 -DOLED" 4 15 -1 -1
run_profile ttgo-lora32-v1_6 old_dual "-DTTGO_LORA32_V1_6 -DFW_BOARD=ttgo_lora32_v1_6 -DOLED" 21 22 -1 -1
run_profile ttgo-lora32-v21 old_dual "-DTTGO_LORA32_V21 -DFW_BOARD=ttgo_lora32_v21 -DOLED" 21 22 -1 -1
run_profile ttgo-t-beam-v1_2 old_dual "-DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2 -DOLED" 13 14 21 22
run_profile esp32-diy-lora-gps old_dual "-DESP32_DIY_LoRa_GPS -DFW_BOARD=esp32_diy_lora_gps -DOLED" 4 15 -1 -1
run_profile ttgo-lora32-v1_8MB new_dual "-DTTGO_LORA32_V1 -DFW_BOARD=ttgo_lora32_v1 -DOLED -DBLUETOOTH -DPPPOS -DCONFIG_IDF_TARGET_ESP32=1" 4 15 -1 -1
run_profile esp32-sh1106_8MB new_dual "-DESP32_SH1106 -DFW_BOARD=esp32_sh1106 -DTTGO_LORA32_V1 -DOLED -DSH1106 -DBLUETOOTH -DPPPOS -DCONFIG_IDF_TARGET_ESP32=1" 4 15 -1 -1
run_profile t-beam-s3-supreme new_dual "-DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme -DCONFIG_IDF_TARGET_ESP32S3=1 -DOLED -DSH1106 -DBLUETOOTH -DPPPOS" 17 18 42 41
run_profile t-beam-s3-bpf new_dual "-DT_BEAM_S3_BPF -DFW_BOARD=t_beam_s3_bpf -DCONFIG_IDF_TARGET_ESP32S3=1 -DOLED -DSH1106 -DBLUETOOTH -DPPPOS" 8 9 -1 -1
run_profile t-beam-s3-1w new_dual "-DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DCONFIG_IDF_TARGET_ESP32S3=1 -DARDUINO_USB_MODE=1 -DCORE_DEBUG_LEVEL=4 -DARDUINO_USB_CDC_ON_BOOT=1 -DOLED -DSH1106 -DBLUETOOTH -DPPPOS" 8 9 -1 -1
run_profile heltec-v3-gps new_dual "-DHELTEC_V3_GPS -DFW_BOARD=heltec_v3 -DCONFIG_IDF_TARGET_ESP32S3=1 -DOLED -DBLUETOOTH -DPPPOS" 17 18 -1 -1
run_profile heltec-htit-tracker new_dual "-DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker -DCONFIG_IDF_TARGET_ESP32S3=1 -DARDUINO_USB_MODE=1 -DARDUINO_USB_CDC_ON_BOOT=1 -DST7735_160x80 -DBLUETOOTH -DPPPOS" -1 -1 -1 -1
run_profile aprs-lora-ht new_dual "-DAPRS_LORA_HT -DFW_BOARD=aprs_lora_ht -DCONFIG_IDF_TARGET_ESP32S3=1 -DSTRIP_PIN=42 -DCORE_DEBUG_LEVEL=4 -DARDUINO_USB_CDC_ON_BOOT=0 -DOLED -DSH1106 -DBLUETOOTH -DPPPOS" 21 47 -1 -1
run_profile aprs-lora-dongle new_dual "-DAPRS_LORA_DONGLE -DFW_BOARD=aprs_lora_dongle -DCONFIG_IDF_TARGET_ESP32S3=1 -DSTRIP_PIN=45 -DARDUINO_USB_MODE=1 -DARDUINO_USB_CDC_ON_BOOT=1 -DST7735_160x80 -DBLUETOOTH -DPPPOS" 21 47 -1 -1
run_profile bv5dj-board old_dual "-DBV5DJ_BOARD -DFW_BOARD=bv5dj -DOLED -DSDCARD" 21 22 -1 -1
run_profile naws4-esp32s3 new_dual "-DNAWS4 -DFW_BOARD=naws4 -DCONFIG_IDF_TARGET_ESP32S3=1 -DCORE_DEBUG_LEVEL=4 -DARDUINO_USB_CDC_ON_BOOT=0 -DRF2 -DPCF85063 -DPPPOS -DMQTT -DMQTT_MAX_PACKET_SIZE=512" 13 14 21 47
run_profile buoy c3 "-DBUOY -DESP32C3_MINI -DFW_BOARD=esp32c3_mini -DOLED" 5 6 -1 -1
run_profile buoy-ht-ct62 c3 "-DBUOY -DHT_CT62 -DFW_BOARD=ht_ct62 -DPPPOS" -1 -1 -1 -1
run_profile buoy-lora-tracker c3 "-DBUOY -DLORA_TRACKER -DFW_BOARD=lora_tracker -DSTRIP_PIN=1 -DPPPOS" -1 -1 -1 -1
