#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp ../../include/config.h ../../include/sensor.h "$tmp/"
touch "$tmp/main.h"
python3 -B ../../tools/product_sensors.py "$tmp"
# A PA with a known curve, none, and two radios of which nobody knows it.
for board in "-DT_BEAM_S3_1W -DFW_BOARD=t_beam_s3_1w" "-DTTGO_T_Beam_V1_2 -DFW_BOARD=ttgo_t_beam_v1_2" "-DNAWS4 -DFW_BOARD=naws4 -DRF2"; do
    "${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
        -DBOARD_HAS_PSRAM $board -DPPPOS -DMQTT -DSYSLOG -DBLUETOOTH -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 -DVERSION='"0.9"' -DVERSION_BUILD='"e"' \
        -Imock -I../config_save/adapter -I"$tmp" -I../../include -I../../src -I../../src/web -I../../lib/LibAPRS_LoRa \
        test.cpp dashboard.cpp ../../src/web/api.cpp ../../src/web/api_dashboard.cpp ../../src/settings/weather.cpp ../../src/settings/schema.cpp ../../src/sensors/monitor.cpp ../../src/storage/flash_gate.cpp -o "$tmp/test"
    "$tmp/test" >> "$tmp/answers"
done
python3 - "$tmp/answers" <<'PY'
import json
import sys

for line in open(sys.argv[1]):
    assert json.loads(line)
PY
