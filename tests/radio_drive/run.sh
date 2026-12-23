#!/bin/sh
# The row of every env in platformio.ini against the list in boards.py, and what keeps to it.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 -B ../../tools/product_sensors.py "$tmp"
export PYTHONDONTWRITEBYTECODE=1
python3 boards.py "$tmp"

json=${1:-../../.pio/libdeps/t_beam_s3_1w/ArduinoJson/src}
touch "$tmp/FS.h"
highest()
{
    limit=$1 type=$2
    shift 2
    "${CXX:-c++}" -std=c++17 -O1 -w -pthread "-DHIGHEST=$limit" "-DRF_TYPE=$type" "$@" -DBOOT_PIN=0 -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 \
        -I../radio_setup/mock -I../config_save/conversion -I../config_save/adapter -I../config -I"$tmp" -isystem "$json" \
        -I../../include -I../../src -I../../src/config -I../../lib/LibAPRS_LoRa -idirafter ../../lib/TimeLib -include WString.h \
        ../../src/radio/setup.cpp ../../src/radio/chip_settings.cpp ../../src/radio/hooks.cpp ../../src/commands/setting_commands.cpp ../../src/config/groups.cpp \
        ../../src/settings/*.cpp ../../src/config/file.cpp ../../src/config/json_fields.cpp ../../src/config/normalize.cpp \
        ../../src/config/persistence.cpp ../../src/config/serial_settings.cpp limit.cpp -o "$tmp/limit"
    "$tmp/limit"
}
highest 12 RF_SX1278 -DT_BEAM_S3_BPF -DFW_BOARD=t_beam_s3_bpf
highest 12 RF_SX1262 -DT_BEAM_S3_BPF -DFW_BOARD=t_beam_s3_bpf
highest 22 RF_SX1262 -DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w
highest 20 RF_SX1278 -DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2
highest 22 RF_SX1262 -DHELTEC_V3_GPS -DFW_BOARD=heltec_v3

for board in "-DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w" "-DT_BEAM_S3_BPF -DFW_BOARD=t_beam_s3_bpf" "-DAPRS_LORA_HT -DFW_BOARD=aprs_lora_ht" "-DESP32_DIY_LoRa_GPS -DFW_BOARD=esp32_diy_lora_gps" "-DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2"; do
    "${CXX:-c++}" -std=c++17 -O1 -Wall -Wextra -Werror -fsanitize=address,undefined $board -I../../include -I../../src \
        ../../src/display/power_text.cpp output.cpp -o "$tmp/output"
    "$tmp/output"
done
