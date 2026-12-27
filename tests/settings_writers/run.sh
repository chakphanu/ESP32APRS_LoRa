#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/settings_writers.XXXXXX")
trap 'rm -r "$tmp"' EXIT
python3 - "$tmp" <<'PY'
from pathlib import Path
import sys

out = Path(sys.argv[1])
gnss = Path("../../src/gnss/task.cpp").read_text()
(out / "gnss.inc").write_text('#include "millis_timer.h"\n' + gnss[gnss.index("static MillisTimer gnssTimeTimer;"):])
start = gnss.index("static tmElements_t receiverTime")
(out / "receiver_time.inc").write_text(gnss[start:gnss.index("\n}\n", start) + 3])
report = Path("../../src/aprs/weather_report.cpp").read_text()
(out / "weather_report.inc").write_text(report[report.index("namespace {"):])
PY
if [ "$#" -eq 0 ]; then
    set -- wire uart_contention wx_contention uart_interleaving wx_interleaving wx_keeps_settings gnss_keeps_settings no_mutex \
        gnss_failure gnss_commands gnss_burst gnss_start_race gnss_role_edit \
        gnss_tcp_transition gnss_tcp_peer gnss_bounded_input gnss_full_line gnss_effective_baud gnss_tnc_mode_edit \
        gnss_start_begin_race gnss_start_no_mutex_race gnss_start_channel_begin \
        gnss_start_channel_create gnss_start_channel_command gnss_start_continuous
fi
if [ "$1" = gnss_quality ]; then
    lib=${2:-../../.pio/libdeps/t_beam_s3_1w/TinyGPSPlus/src}
    set -- gnss_quality
    "${CXX:-c++}" -std=c++17 -Os -DARDUINO -I../gnss_quality/mock -I"$lib" \
        -c "$lib/TinyGPS++.cpp" -o "$tmp/tinygps.o"
fi
build() {
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread \
        -I../config_save/adapter -I"$tmp" -I../../include -I../../src -I../../src/config -I../../src/gnss -idirafter ../../lib/TimeLib \
        -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 -DFW_BOARD=own_board $ppp \
        -Wl,--wrap=time,--wrap=calloc,--wrap=vsnprintf,--wrap=__vsnprintf_chk \
        ../../src/weather/adapter.cpp ../../src/weather/fields.cpp ../../src/weather/rain.cpp \
        ../../src/weather/aprs.cpp ../../src/weather/json.cpp \
        ../../src/config/persistence.cpp ../../src/config/serial_settings.cpp ../../src/aprs/line.cpp ../../src/aprs/position_text.cpp ../memory_ledger/stub.cpp test.cpp "$@" -o "$tmp/test"
}
for uart in 2 3; do
    ppp=""
    if [ "$uart" = 3 ]; then
        ppp="-DPPPOS"
    fi
    if [ "$1" = gnss_quality ]; then
        build -DGNSS_QUALITY_TEST -include ../gnss_quality/mock/Arduino.h -I"$lib" \
            ../../src/gnss/quality.cpp "$tmp/tinygps.o"
    else
        build
    fi
    for mode in "$@"; do
        timeout 10s "$tmp/test" "$mode"
    done
done
