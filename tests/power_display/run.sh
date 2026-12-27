#!/bin/sh
# The real display code together with the real power code, on a host. The rest of the board
# comes from the test of the power code.
set -eu
cd "$(dirname "$0")"
root=../..
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# run PANEL BOARD CASE...: the display code asks for the panel, the power code for the board.
run() {
    objects=
    case "$1" in *OLED*) driver=oled.cpp ;; *) driver=st7735.cpp ;; esac
    for file in panel.cpp "$root"/src/display/boot.cpp "$root"/src/display/runtime.cpp "$root"/src/display/panel_state.cpp \
        "$root/src/display/$driver" "$root"/src/display/warning.cpp; do
        object=$tmp/$(basename "$file" .cpp).o
        # The colour panel needs the pins of a board that has one.
        case "$driver" in oled.cpp) profile="-DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme" ;;
            *) profile="-DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker" ;; esac
        "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -Wno-unused-parameter $1 $profile -include names.h -I. \
            -I../i2c_display/mock -I"$root/include" -I"$root/src" -c "$file" -o "$object"
        objects="$objects $object"
    done
    "${CXX:-c++}" -std=c++17 -Os -pthread -Wall -Wextra -Werror -Wno-unused-function -D__XTENSA__ $2 -DSOC_PM_SUPPORT_RTC_SLOW_MEM_PD=1 \
        -DPOWER_FSM_TEST -DPOWER_STATUS_TEST -DVERSION='"1.0"' -DVERSION_BUILD='"x"' -I../power_lifecycle/mock -I"$root/include" -I"$root/src" \
        "$root/src/app/power_lifecycle.cpp" "$root/src/app/firmware_update.cpp" "$root/src/board/pmu_rails.cpp" "$root/src/board/pmu_state.cpp" "$root/src/app/power_activity.cpp" \
        "$root/src/radio/poll.cpp" "$root/src/app/task_lifecycle.cpp" "$root/src/sensors/lifecycle.cpp" \
        "$root/src/board/battery_state.cpp" "$root/src/network/link.cpp" "$root/src/app/input.cpp" \
        ../memory_ledger/stub.cpp test.cpp $objects -o "$tmp/test"
    shift 2
    for test in "$@"; do
        timeout 10s "$tmp/test" "$test"
    done
}
oled="-DOLED -DSSD1306"
run "$oled" "-DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme" cut_a cut_b cut_c button rail_a rail_b
run -DST7735_160x80 "-DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme" cut_a cut_b cut_c button rail_a rail_b # No board has both.
run "$oled" "-DHELTEC_V3_GPS -DFW_BOARD=heltec_v3" pin36
run -DST7735_160x80 "-DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker" pin3
