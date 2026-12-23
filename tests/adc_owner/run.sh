#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/adc-owner.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
src=${ADC_OWNER_SOURCE:-../../src/board/adc.cpp}
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for profile in ht heltec_tracker heltec_v3 one_w buoy esp32 c6 no_mutex no_static; do
        case "$profile" in
            ht) flags="-DCONFIG_IDF_TARGET_ESP32S3=1 -DAPRS_LORA_HT -DFW_BOARD=aprs_lora_ht";;
            heltec_tracker) flags="-DCONFIG_IDF_TARGET_ESP32S3=1 -DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker";;
            heltec_v3) flags="-DCONFIG_IDF_TARGET_ESP32S3=1 -DHELTEC_V3_GPS -DFW_BOARD=heltec_v3";;
            one_w) flags="-DCONFIG_IDF_TARGET_ESP32S3=1 -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w";;
            buoy) flags="-DCONFIG_IDF_TARGET_ESP32C3=1 -DBUOY -DHT_CT62 -DFW_BOARD=ht_ct62";;
            esp32) flags="-DCONFIG_IDF_TARGET_ESP32=1 -DOWN_BOARD -DFW_BOARD=own_board";;
            c6) flags="-DCONFIG_IDF_TARGET_ESP32C6=1 -DOWN_BOARD -DFW_BOARD=own_board";;
            no_mutex) flags="-DCONFIG_IDF_TARGET_ESP32S3=1 -DconfigUSE_MUTEXES=0 -DOWN_BOARD -DFW_BOARD=own_board";;
            no_static) flags="-DCONFIG_IDF_TARGET_ESP32S3=1 -DconfigSUPPORT_STATIC_ALLOCATION=0 -DOWN_BOARD -DFW_BOARD=own_board";;
        esac
        # shellcheck disable=SC2086
        "$cxx" -std=c++17 -Os -g -fno-exceptions -fno-rtti -Wall -Wextra -Werror \
            -pthread $flags -Imock -I../adc_driver/mock -I../../include -I../../src/board \
            test.cpp "$src" -o "$tmp/test"
        if [ "$profile" = no_mutex ] || [ "$profile" = no_static ]; then
            "$tmp/test" init-fail
        else
            for test in init-fail init inputs claims failures resume overlap battery early-conflict early-failure gate-conflict resume-gate-failure first-gate-failure digital-input direct-wake-read deferred-resume deferred-gate-resume; do
                "$tmp/test" "$test"
            done
        fi
        printf '%s %s: passed\n' "$cxx" "$profile"
    done
done

./cross_fixture.sh
