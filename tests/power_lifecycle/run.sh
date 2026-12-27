#!/bin/sh
set -eu
cd "$(dirname "$0")"
source=${SOURCE_ROOT:-../..}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
passes="boot_aprs boot_poll sensor_busy_a sensor_busy_b sensor_late_a sensor_late_b sensor_tx_a sensor_tx_b sensor_mode_a sensor_mode_b sensor_read_a sensor_read_b sensor_control_a sensor_control_b sensor_activity_a sensor_activity_b sensor_tick_a sensor_tick_b tick_claim_a tick_claim_b normal_a normal_b normal_c usb_a usb_b usb_c usb_late_b pause network socket manual_a manual_b b_wifi_disabled manual_retry boot_retry pins_a pins_b pin_undefined force_pending wake_pending busy_read retry_admission buoy_low buoy_low_c buoy_low_c_missing buoy_low_retry buoy_low_b_return buoy_low_c_starting light_error strict_timers retry_b_activity revalidate_read revalidate_tx revalidate_mode revalidate_off gate_a gate_b gate_c gate_pmu gate_pmu_b gate_pmu_c gate_pmu_read gate_pmu_wake cut_a cut_b cut_board_a cut_board_b cut_board_c cut_c cut_display gate_resume gate_callbacks shutdown_activity gate_activity_a gate_activity_b gate_activity_c gate_late_config_a gate_late_config_b gate_late_config_c gate_network_config button_shutdown button_gate button_config button_parked button_cut button_cut_parked button_pmu button_late_config button_wake_pending button_wake_pause"
passes="$passes ota_b ota_c boot_serial boot_gnss boot_disable"
regressions="a_to_b a_to_c a_to_off b_to_a b_to_c b_to_off inet charging time_sleep restart_network restart_sensor restart_both rail_a rail_b rail_fail_a rail_fail_b rail_long_a rail_long_b cut_stuck_c cut_stuck_button radio_kept_a radio_kept_b radio_unused_b wake_sources_over radio_wakes_b pmu_event_b rail_radio_kept rails_per_mode radio_other_pin_a radio_unused_a radio_unused_button radio_rest_c radio_rest_button radio_rest_button_parked radio_a_hal radio_b_hal radio_a_fifo radio_b_fifo_error radio_b_rf2_disabled radio_rail_retry board_rail_contention board_rail_failure"
wakecases="late late_forced serialized serialized_forced awake_radio awake_button normal_tx button_tx before_commit after_commit empty_poll retry_radio retry_button retry_idle retry_network retry_socket retry_manual pause_radio pause_button pause_plain pause_tick network_claim network_tick socket_rollback c_radio c_plain c_mode c_off c_read c_tx c_activate c_tick cross_task cached raise_a raise_b raise_c lower_a lower_b lower_c gnss restore_a restore_b live_restore_a live_restore_b"
for test in $wakecases charging_awake charging_parked retry_charge pause_charge live_charge_a live_charge_b; do
    passes="$passes wakecase_$test"
done
failed=0
fsm_flags=
if [ -f "$source/src/app/power_fsm.h" ]; then
    fsm_flags=-DPOWER_FSM_TEST
    "${CXX:-c++}" -std=c++17 -Os -pthread -Wall -Wextra -Werror \
        -I"$source/include" -I"$source/src" fsm_test.cpp -o "$tmp/fsm"
    "$tmp/fsm"
fi
if [ -f "$source/include/app/power_status.h" ]; then
    fsm_flags="$fsm_flags -DPOWER_STATUS_TEST"
    passes="$passes snapshot_interleave snapshot_restore"
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror \
        -I"$source/include" status_test.cpp "$source/src/app/power_status.cpp" -o "$tmp/status"
    "$tmp/status"
fi
naws_cases=""
for readiness in online gpio incomplete busy; do
    for mode in a b c button; do
        naws_cases="$naws_cases naws_${readiness}_$mode"
    done
done
for board in supreme v1_2 bpf one_watt c3 buoy naws; do
    case "$board" in
        supreme) flags="-D__XTENSA__ -DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme -DSOC_USB_SERIAL_JTAG_SUPPORTED=1 -DSOC_PM_SUPPORT_RTC_SLOW_MEM_PD=1" ;;
        v1_2) flags="-D__XTENSA__ -DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2 -DSOC_PM_SUPPORT_RTC_SLOW_MEM_PD=1" ;;
        bpf) flags="-D__XTENSA__ -DT_BEAM_S3_BPF -DFW_BOARD=t_beam_s3_bpf -DSOC_USB_SERIAL_JTAG_SUPPORTED=1 -DSOC_PM_SUPPORT_RTC_SLOW_MEM_PD=1" ;;
        one_watt) flags="-D__XTENSA__ -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DSOC_USB_SERIAL_JTAG_SUPPORTED=1 -DSOC_PM_SUPPORT_RTC_SLOW_MEM_PD=1" ;;
        c3) flags="-U__XTENSA__ -DOWN_BOARD -DFW_BOARD=own_board -DSOC_USB_SERIAL_JTAG_SUPPORTED=1" ;;
        buoy) flags="-U__XTENSA__ -DBUOY -DHT_CT62 -DFW_BOARD=ht_ct62 -DSOC_USB_SERIAL_JTAG_SUPPORTED=1" ;;
        naws) flags="-D__XTENSA__ -DNAWS4 -DFW_BOARD=naws4 -DSOC_USB_SERIAL_JTAG_SUPPORTED=1 -DPOWER_LIFECYCLE_APP_TEST -DSOC_PM_SUPPORT_RTC_SLOW_MEM_PD=1" ;;
    esac
    echo "BOARD $board"
    "${CXX:-c++}" -std=c++17 -Os -pthread -Wall -Wextra -Werror $flags $fsm_flags \
        -DVERSION='"1.0"' -DVERSION_BUILD='"x"' \
        -Imock -I"$source/include" -I"$source/src" \
        "$source/src/app/power_lifecycle.cpp" "$source/src/app/firmware_update.cpp" "$source/src/board/pmu_rails.cpp" "$source/src/board/pmu_state.cpp" "$source/src/app/power_activity.cpp" \
        "$source/src/radio/poll.cpp" "$source/src/app/task_lifecycle.cpp" \
        "$source/src/sensors/lifecycle.cpp" "$source/src/board/battery_state.cpp" \
        "$source/src/network/link.cpp" "$source/src/app/input.cpp" ../memory_ledger/stub.cpp test.cpp -o "$tmp/test"
    for test in $passes $regressions $naws_cases; do
        case "$test:$board" in
            naws_*:naws) ;;
            *:naws|naws_*:*) continue ;;
            buoy_low*:buoy) ;;
            *:buoy) continue ;;
            wakecase_charging_*:c3|wakecase_charging_*:one_watt|wakecase_retry_charge:c3|wakecase_retry_charge:one_watt|wakecase_pause_charge:c3|wakecase_pause_charge:one_watt|wakecase_live_charge_*:c3|wakecase_live_charge_*:one_watt) continue ;;
            gate_pmu*:c3|gate_pmu*:one_watt|button_pmu:c3|button_pmu:one_watt|cut_a:c3|cut_a:one_watt|cut_b:c3|cut_b:one_watt|cut_c:c3|cut_c:one_watt|cut_display:c3|cut_display:one_watt|charging:c3|charging:one_watt|rail_*:c3|rail_*:one_watt|radio_rail_retry:c3|radio_rail_retry:one_watt|board_rail_*:supreme|board_rail_*:v1_2|board_rail_*:bpf|buoy_low*:v1_2|buoy_low*:bpf|cut_display:v1_2|cut_display:bpf|board_rail_*:one_watt|buoy_low*:supreme|buoy_low*:one_watt|buoy_low*:c3) continue ;;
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
for flags in "-D__XTENSA__ -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w" "-U__XTENSA__ -DOWN_BOARD -DFW_BOARD=own_board" "-D__XTENSA__ -DHELTEC_V3_GPS -DFW_BOARD=heltec_v3" "-D__XTENSA__ -DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker"; do
    "${CXX:-c++}" -std=c++17 -Os -pthread -Wall -Wextra -Werror $flags -DPOWER_TEST_LOG \
        -Imock -I"$source/include" -I"$source/src" \
        "$source/src/board/power.cpp" board_test.cpp -o "$tmp/board"
    "$tmp/board"
done
SOURCE_ROOT="$source" ../i2c_pmu/run.sh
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
active = re.search(r"^std::atomic<bool> rf2TxActive.*?;", (lib / "radio_rf2.cpp").read_text(), re.M).group()
assert len(definitions) == 2
ports = ("struct RadioPort { const std::atomic<bool> *txActive; };\n"
         "constexpr RadioPort rf1Port{nullptr};\n#ifdef RF2\n" + active + "\n"
         "constexpr RadioPort rf2Port{&rf2TxActive};\nconstexpr const RadioPort *radioPorts[] = {&rf1Port, &rf2Port};\n"
         "#else\nconstexpr const RadioPort *radioPorts[] = {&rf1Port};\n#endif\n")
Path(sys.argv[2]).write_text(declaration + "\n" + ports + "\n".join(definitions) + "\n")
PY
for flags in -URF2 -DRF2; do
    "${CXX:-c++}" -std=c++17 -Os -pthread -Wall -Wextra -Werror "$flags" -I"$tmp" \
        radio_guard_test.cpp -o "$tmp/radio_guard"
    "$tmp/radio_guard"
done
exit "$failed"
