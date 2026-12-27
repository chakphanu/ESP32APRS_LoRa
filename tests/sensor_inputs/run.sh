#!/bin/sh
set -eu
cd "$(dirname "$0")"
root=$(realpath ../..)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
printf '#include "%s/src/sensors/worker.cpp"\n#include "%s/test.cpp"\n' "$root" "$PWD" > "$tmp/combined.cpp"
python3 -B "$root/tools/product_sensors.py" "$tmp"
for board in ${SENSOR_BOARDS:-xtensa xtensa_cdc one_watt axp_supreme axp_bpf axp_v12 naws4 c3 tracker heltec ht buoy}; do
    case "$board" in
        xtensa) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DARDUINO_USB_CDC_ON_BOOT=0 -DOWN_BOARD -DFW_BOARD=own_board" ;;
        xtensa_cdc) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DOWN_BOARD -DFW_BOARD=own_board -DARDUINO_USB_CDC_ON_BOOT=1" ;;
        one_watt) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w -DARDUINO_USB_CDC_ON_BOOT=1" ;;
        axp_supreme) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme" ;;
        axp_bpf) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DT_BEAM_S3_BPF -DFW_BOARD=t_beam_s3_bpf" ;;
        axp_v12) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2" ;;
        naws4) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DNAWS4 -DFW_BOARD=naws4" ;;
        tracker) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker" ;;
        heltec) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DHELTEC_V3_GPS -DFW_BOARD=heltec_v3" ;;
        ht) flags="-D__XTENSA__ -DSOC_I2C_NUM=2 -DAPRS_LORA_HT -DFW_BOARD=aprs_lora_ht" ;;
        buoy) flags="-DCONFIG_IDF_TARGET_ESP32C3 -DSOC_I2C_NUM=1 -DBUOY -DHT_CT62 -DFW_BOARD=ht_ct62" ;;
        c3) flags="-DCONFIG_IDF_TARGET_ESP32C3 -DSOC_I2C_NUM=1 -DOWN_BOARD -DFW_BOARD=own_board" ;;
    esac
    echo "BOARD $board"
    "${CXX:-c++}" -std=c++17 -Os $flags -Imock -I../i2c_device/mock -I"$root/src/sensors" -I"$tmp" -I"$root/include" -I"$root/src" \
        "$tmp/combined.cpp" models/*.cpp "$root/src/weather/fields.cpp" "$root/src/weather/rain.cpp" "$root/src/sensors/sensor.cpp" "$root/src/sensors/adc.cpp" \
        "$root/src/board/battery_state.cpp" "$root/src/board/battery_voltage.cpp" "$root/src/sensors/battery.cpp" "$root/src/sensors/cpu_temperature.cpp" "$root/src/sensors/gnss.cpp" \
        "$root/src/sensors/logic.cpp" "$root/src/sensors/fan.cpp" "$root/src/board/fan_pwm.cpp" "$root/src/sensors/pulse.cpp" "$root/src/sensors/pulse_plan.cpp" "$root/src/sensors/ntc.cpp" \
        "$root/src/sensors/modbus.cpp" "$root/src/sensors/modbus/"*.cpp "$root/src/sensors/i2c/"*.cpp \
        "$root/src/sensors/lifecycle.cpp" "$root/src/sensors/snapshot.cpp" "$root/src/sensors/core.cpp" "$root/src/sensors/binding.cpp" "$root/src/sensors/rows.cpp" "$root/src/bus/i2c_device.cpp" "$root/src/config/serial_settings.cpp" -o "$tmp/test"
    cases="startup sht_busy_between_probes mcp_busy_after_reset si_ready_reload other_i2c_drivers sht_probe mcp_probe mcp_missing i2c_disabled i2c_unready i2c_init_busy bme_address_group ads_init_fail i2c_nested i2c_pin_conflict i2c_missing ads0 ads0_busy startup_wait_power restart mb_commit mb_disable_de mb_post_response mb_commit_next mb_disable_de_next adc_same_pin adc_cadence adc_same_pin_cadence adc_group_rows adc_max_rows adc_scan_wrap adc_commit adc_post_reset adc_commit_next adc_reload_next mb_control mb_disabled_guard mb_physical mb_rx_only mb_conflict mb_de_conflict mb_invalid mb_invalid_negative mb_profile_edit mb_route_edit mb_nested mb_nested_no_de mb_timeout_loss mb_park mb_slave_ids adc_post_next reset_during_ads mb_aba mb_aba_cycles mb_alternating mb_enable_de mb_de_transport_off mb_de_transport_disable mb_de_transport_enable row_identity row_coeff unit_only post_during_init post_during_init_pulse failed_post_during_init edit_during_init_pulse reload_during_init_pulse writer_during_init_pulse writer_post_during_init unrelated_during_init enable_earlier_row_init warm_due rain_wx_cal_post_ch0 rain_wx_cal_post_ch1 rain_cal_ch0 rain_cal_ch1 name_only unrelated_edit rain_b_ch0 rain_b_ch1 rate_only label_padding settings_contention rain_a_ch0 rain_a_ch1 rain_post_same cold_writer cancel_after_ack completed_transaction_tick empty_read_refresh stale_reading dead_sensor_latch"
    cases="$cases snapshot_transaction snapshot_versions snapshot_contention snapshot_reset snapshot_immutable snapshot_physical snapshot_current"
    cases="$cases gnss_pair gnss_before_fix gnss_disabled gnss_busy gnss_empty gnss_lost"
    cases="$cases cpu_single cpu_canceled cpu_resolved cpu_pair cpu_retry cpu_nonfinite cpu_unsupported cpu_no_recipient port_left_out"
    cases="$cases logic_level logic_control logic_canceled logic_resolved logic_pulse logic_release logic_cleanup logic_retry logic_claim logic_invalid logic_first"
    cases="$cases pulse_light_sleep pulse_light_sleep_rain pulse_deep_sleep pulse_deep_sleep_rain pulse_retry_first pulse_retry_last pulse_retry_wrap pulse_rain_set pulse_canceled pulse_release_retry pulse_attach_retry pulse_rain_rebind pulse_adc_busy pulse_control pulse_reconfigure pulse_post_old_pin pulse_post_pending pulse_reload_old_pin pulse_reload_enable pulse_init_attempted pulse_reload_reenable pulse_unavailable_reenable pulse_calibration pulse_swap pulse_first_receiver pulse_dedup pulse_conflict pulse_conflict_ready pulse_invalid_width pulse_other_channel"
    cases="$cases mb_wrong_slave mb_wrong_slave_m701 mb_wrong_slave_pzem mb_address_guards mb_address_guards_disabled mb_query_boundaries mb_source_edit mb_response_values mb_group_retry mb_unsupported_trigger mb_pzem_function mb_signed reading_boundary ccs_tvoc mb_generic_targets"
    cases="$cases adc_failure_trigger adc_failure_other adc_ntc_range adc_full_address adc_failure_snapshot adc_failure_reset adc_unsupported_trigger adc_failure_wrap"
    cases="$cases addressed_retry addressed_init_outcome addressed_generation addressed_lifetime addressed_guards addressed_capture addressed_reload_capture addressed_wake addressed_wake_post addressed_recreate ccs_recovery"
    cases="$cases sht_4x sht_2x sht_3x sht_c1 sht_dual sht_confirm sht_missing sht_crc sht_status sht_short sht_generation sht_wake sht_epoch_between sht_epoch_repeated"
    cases="$cases ads_channels ads_faults ads_numeric ads_poll ads_poll_wrap ads_generation ads_reactivate ads_removed ads_dual_init ads_dual_read ads1_address ads_bus_edit ads_wake ads_adjacent ads_adjacent_stuck"
    cases="$cases ads_channel_width ads1_channel_width mcp_channel_width"
    cases="$cases mcp_channels mcp_late_enable mcp_wait mcp_epoch mcp_contended mcp_wake mcp_timeout mcp_reset_nack"
    cases="$cases aht_dual aht_retry aht_init_nack aht_calibration aht_busy aht_no_status aht_short aht_frame_busy aht_frame_uncalibrated aht_generation aht_wake aht_reactivate aht_edit"
    cases="$cases fixed_retry fixed_initial_failure fixed_guards fixed_init_status fixed_generation fixed_lifetime fixed_capture fixed_ina_capture fixed_wake fixed_recreate fixed_wake_post fixed_read_status fixed_read_retry fixed_unsupported_trigger"
    if [ "$board" != c3 ]; then
        cases="$cases si_dual_lock si_conflict si_changed_binding si_reload_during_init post_during_init_si edit_during_init_si reload_during_init_si"
    else
        cases="$cases i2c_missing_controller mb_unsupported"
    fi
    case "$board" in
        axp_supreme|axp_bpf|axp_v12) cases="$cases axp_cadence axp_scan_wrap" ;;
        naws4|xtensa|xtensa_cdc|c3) cases="$cases axp_unsupported_profile" ;;
    esac
    cases="$cases analog_inputs analog_start analog_inactive"
    case "$board" in
        one_watt) cases="$cases analog_pin_conflict analog_battery analog_fan analog_fixed_de startup_fan fan_policy fan_failures fan_ownership fan_wrap fan_handoff" ;;
        tracker|heltec|ht|buoy) cases="analog_pin_conflict analog_battery analog_fixed_de" ;;
    esac
    for test in ${SELECT_TESTS:-$cases}; do
        if ! timeout 5s "$tmp/test" "$test" > "$tmp/result" 2>&1; then
            cat "$tmp/result"
            exit 1
        fi
        echo "PASS $test"
    done
done
