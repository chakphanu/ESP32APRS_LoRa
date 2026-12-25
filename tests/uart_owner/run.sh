#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for cxx in "${CXX:-g++}" "${CLANGXX:-clang++}"; do
    for std in c++17 c++20; do
        for target in legacy_2 hp_3 legacy_lp new_lp onew; do
            case "$target" in
                legacy_2) traits="-DSOC_UART_NUM=2 -DSOC_UART_HP_NUM=2 -DESP_ARDUINO_VERSION=30103 -DOWN_BOARD -DFW_BOARD=own_board" ;;
                hp_3) traits="-DSOC_UART_NUM=3 -DSOC_UART_HP_NUM=3 -DESP_ARDUINO_VERSION=30306 -DAPRS_LORA_HT -DFW_BOARD=aprs_lora_ht" ;;
                legacy_lp) traits="-DSOC_UART_NUM=3 -DSOC_UART_HP_NUM=2 -DESP_ARDUINO_VERSION=30103 -DOWN_BOARD -DFW_BOARD=own_board" ;;
                new_lp) traits="-DSOC_UART_NUM=3 -DSOC_UART_HP_NUM=2 -DESP_ARDUINO_VERSION=30306 -DSOC_UART_LP_NUM=1 -DOWN_BOARD -DFW_BOARD=own_board" ;;
                onew) traits="-DSOC_UART_NUM=3 -DSOC_UART_HP_NUM=3 -DESP_ARDUINO_VERSION=30306 -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w" ;;
            esac
            for mode in 0 1; do
                for cdc in 0 1; do
                    "$cxx" -std="$std" -Os -pthread -funsigned-char -Wall -Wextra -Werror $traits \
                        -DARDUINO_USB_MODE="$mode" -DARDUINO_USB_CDC_ON_BOOT="$cdc" \
                        -Imock -I../../include -I../../src/bus test.cpp ../../src/bus/uart.cpp ../../src/bus/uart_policy.cpp -o "$tmp/test"
                    for scenario in rx terminal conflict demand failure ppp ppp_failed external_no_driver external_unclaimed modbus prebound prebound_modbus prebound_modbus_third implicit bad overlap third \
                        partial observation inactive inactive_idle yaesu diagnostics debug foreign transfer_blocked autodetect \
                        board_guard alias_timeout conflict_admission inactive_at inactive_modbus future_gnss_peer \
                        prospective_de dedicated_boot dedicated_late dedicated_partial_rx dedicated_partial_tx \
                        ht_disabled ht_terminal ht_disabled_terminal ht_late ht_late_prebound ht_boot_legacy \
                        ht_uart0_enabled ht_ppp_invalid ht_driver_active ht_ppp_owner ht_ppp_invalid_boot \
                        exclusion_mask exclusion_reservations exclusion_failed exclusion_unverified \
                        exclusion_demand exclusion_modbus exclusion_ppp exclusion_boot exclusion_ppp_failure \
                        pin_set_reservation pin_set_gnss pin_set_modbus \
                        console_queue console_queue_debug console_queue_no_memory; do
                        "$tmp/test" "$scenario"
                    done
                    printf '%s %s %s MODE=%s CDC=%s passed\n' "$cxx" "$std" "$target" "$mode" "$cdc"
                done
            done
        done
    done
done
