#!/bin/sh
set -eu
ulimit -c 0
cd "$(dirname "$0")"
old_core=${1:-"${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/framework-arduinoespressif32/cores/esp32"}
new_core=${2:-$old_core}
source=${3:-../../src/network/ppp.cpp}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 extract_caller.py "$tmp/caller.inc"
for version in old new; do
    if [ "$version" = old ]; then
        core=$old_core
        ppp=../../lib_extra/PPP/src
        flags="-DOWN_BOARD -DFW_BOARD=own_board"
    else
        core=$new_core
        ppp="$new_core/../../libraries/PPP/src"
        flags="-DNAWS4 -DFW_BOARD=naws4 -DMOCK_NEW_PPP"
    fi
    cp "$core"/WString.cpp "$core"/WString.h "$core"/stdlib_noniso.h "$core"/stdlib_noniso.c \
       "$core"/Stream.cpp "$core"/Stream.h "$core"/Print.cpp "$core"/Print.h "$core"/Printable.h "$tmp/"
    printf '#define memcpy_P memcpy\n#define PSTR(x) x\n' > "$tmp/pgmspace.h"
    printf '#define log_e(...) ((void)0)\n#define log_w(...) ((void)0)\n' > "$tmp/esp32-hal-log.h"
    touch "$tmp/esp_system.h"
    "${CC:-cc}" -std=gnu11 -Os -I"$tmp" -c "$tmp/stdlib_noniso.c" -o "$tmp/noniso.o"
    for cdc in 0 1; do
        "${CXX:-c++}" -std=gnu++17 -Os -funsigned-char -DPPPOS -DSOC_UART_NUM=3 \
            -DARDUINO_USB_CDC_ON_BOOT="$cdc" $flags \
            -Imock -I"$tmp" -I"$ppp" -I../../include -idirafter ../network_events/mock \
            test.cpp "$source" ../../src/network/ppp_link.cpp "$tmp/WString.cpp" "$tmp/Stream.cpp" \
            "$tmp/Print.cpp" "$tmp/noniso.o" -o "$tmp/test"
        for test in busy disabled invalid apn_terminator pin_terminator invalid_pin bad_profile pre_end post_end \
                    no_reset reset_claim reset_tag reset_lost_begin \
                    setpins_fail setpins_conflict lost_claim apn_fail pin_fail begin_fail \
                    late_edit no_sim success success_low begin_fail_low cooldown no_mutex retry_after_fail retry_after_no_sim \
                    registration_timeout link_timeout caller_connected_busy caller_google_busy \
                    caller_disconnected_busy caller_start_busy caller_wrap caller_event \
                    caller_cancel_disable caller_cancel_route caller_zero_cooldown \
                    caller_normal_wrap caller_normal_event caller_route_during_ping \
                    caller_route_during_retry caller_delayed_enable caller_long_connected \
                    caller_disabled_no_probe caller_station_up \
                    caller_loss_during_start; do
            "$tmp/test" "$test"
        done
        printf '%s CDC=%s passed\n' "$version" "$cdc"
    done
done
