#!/bin/sh
set -eu
cd "$(dirname "$0")"
source=${SOURCE_ROOT:-../..}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
passes="normal_a normal_b normal_c pause network socket manual_a manual_b b_wifi_disabled manual_retry boot_retry pins_a pins_b pin_undefined force_pending wake_pending busy_read retry_admission buoy_low buoy_low_c buoy_low_c_missing buoy_low_retry buoy_low_b_return buoy_low_c_starting light_error strict_timers retry_b_activity revalidate_read revalidate_tx revalidate_mode revalidate_off"
regressions="a_to_b a_to_c a_to_off b_to_a b_to_c b_to_off inet charging time_sleep restart_network restart_sensor restart_both rail_a rail_b rail_fail_a rail_fail_b radio_a_hal radio_b_hal radio_a_fifo radio_b_fifo_error radio_b_rf2_disabled radio_rail_retry board_rail_contention board_rail_failure"
failed=0
fsm_flags=
if [ -f "$source/src/app/power_fsm.h" ]; then
    fsm_flags=-DPOWER_FSM_TEST
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror \
        -I"$source/include" -I"$source/src" fsm_test.cpp -o "$tmp/fsm"
    "$tmp/fsm"
fi
for board in supreme one_watt c3 buoy; do
    case "$board" in
        supreme) flags="-D__XTENSA__ -DT_BEAM_S3_SUPREME -DSOC_PM_SUPPORT_RTC_SLOW_MEM_PD=1" ;;
        one_watt) flags="-D__XTENSA__ -DT_BEAM_S3_1W -DSOC_PM_SUPPORT_RTC_SLOW_MEM_PD=1" ;;
        c3) flags="-U__XTENSA__" ;;
        buoy) flags="-U__XTENSA__ -DBUOY" ;;
    esac
    echo "BOARD $board"
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror $flags $fsm_flags \
        -DVERSION='"1.0"' -DVERSION_BUILD='"x"' \
        -Imock -I"$source/include" -I"$source/src" \
        "$source/src/app/power_lifecycle.cpp" "$source/src/app/task_lifecycle.cpp" \
        "$source/src/network/link.cpp" "$source/src/app/input.cpp" test.cpp -o "$tmp/test"
    for test in $passes $regressions; do
        case "$test:$board" in
            buoy_low*:buoy) ;;
            *:buoy) continue ;;
            charging:c3|charging:one_watt|rail_*:c3|rail_*:one_watt|radio_rail_retry:c3|radio_rail_retry:one_watt|board_rail_*:supreme|board_rail_*:one_watt|buoy_low*:supreme|buoy_low*:one_watt|buoy_low*:c3) continue ;;
        esac
        status=0
        timeout 10s "$tmp/test" "$test" || status=$?
        want=0
        if [ "$status" != "$want" ]; then
            echo "UNEXPECTED $test ($status, expected $want)"
            failed=1
        fi
    done
done
for flags in "-D__XTENSA__ -DT_BEAM_S3_1W" "-U__XTENSA__ -DST7735_LED_K_Pin=8" "-D__XTENSA__ -DNAWS4 -DST7735_LED_K_Pin=8"; do
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror $flags -DPOWER_TEST_LOG \
        -Imock -I"$source/include" -I"$source/src" \
        "$source/src/board/power.cpp" board_test.cpp -o "$tmp/board"
    "$tmp/board"
done
python3 - "$source" "$tmp/radio_guard.inc" <<'PY'
from pathlib import Path
import re
import sys

# Compile the production guard declaration and definitions against the mock
# FreeRTOS API without replacing the rest of the radio HAL.
lib = Path(sys.argv[1]) / "lib/LibAPRS_LoRa"
header = (lib / "LibAPRSesp.h").read_text()
source = (lib / "LibAPRS.cpp").read_text()
declaration = re.search(r"^class RadioRestoreGuard\n\{.*?^\};", header, re.M | re.S).group()
definitions = re.findall(r"^RadioRestoreGuard::~?RadioRestoreGuard\(\)\n\{.*?^\}", source, re.M | re.S)
active = re.search(r"^static std::atomic<bool> rf2TxActive.*?;", source, re.M).group()
assert len(definitions) == 2
Path(sys.argv[2]).write_text(declaration + "\n#ifdef RF2\n" + active + "\n#endif\n" +
                             "\n".join(definitions) + "\n")
PY
for flags in -URF2 -DRF2; do
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror "$flags" -I"$tmp" \
        radio_guard_test.cpp -o "$tmp/radio_guard"
    "$tmp/radio_guard"
done
exit "$failed"
