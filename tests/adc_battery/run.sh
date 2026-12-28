#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/adc-battery.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
for board in HELTEC_HTIT_TRACKER HELTEC_V3_GPS APRS_LORA_HT T_BEAM_S3_1W TTGO_T_Beam_V1_2 NAWS4; do
    case "$board" in TTGO_T_Beam_V1_2) stem=ttgo_t_beam_v1_2 ;; HELTEC_HTIT_TRACKER) stem=heltec_tracker ;; HELTEC_V3_GPS) stem=heltec_v3 ;; *) stem=$(printf %s "$board" | tr A-Z a-z) ;; esac
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -D"$board" -DFW_BOARD="$stem" \
        -Imock -I../../include -I../power_lifecycle/mock test.cpp ../../src/board/battery.cpp ../../src/board/battery_voltage.cpp ../../src/board/battery_state.cpp -o "$tmp/test"
    printf "%s\n" "$board"
    "$tmp/test" failure
    "$tmp/test"
done
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread \
    -I../power_lifecycle/mock -I../../include -I../../src/board \
    state_test.cpp ../../src/board/battery_state.cpp -o "$tmp/state"
timeout 10 "$tmp/state"
