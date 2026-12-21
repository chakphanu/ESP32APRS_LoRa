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
(out / "gnss.inc").write_text(gnss[gnss.index("unsigned long gnssTimeInterval"):])
weather = Path("../../src/sensors/weather.cpp").read_text()
# Keep all formatter helpers and shared state; omit the unrelated CSV ingress.
(out / "weather.inc").write_text(weather[weather.index("WeatherData weather;"):
                                          weather.index("bool getCSV2Wx(")] +
                                weather[weather.index("void getSensor("):])
report = Path("../../src/aprs/weather_report.cpp").read_text()
(out / "weather_report.inc").write_text(report[report.index("String wx_report("):])
PY
if [ "$#" -eq 0 ]; then
    set -- wire uart_contention wx_contention uart_interleaving wx_interleaving no_mutex \
        gnss_failure gnss_commands gnss_burst gnss_start_race gnss_role_edit \
        gnss_tcp_transition gnss_full_line gnss_effective_baud gnss_tnc_mode_edit \
        gnss_start_begin_race gnss_start_no_mutex_race gnss_start_channel_begin \
        gnss_start_channel_create gnss_start_channel_command gnss_start_continuous
fi
if [ "$1" = gnss_quality ]; then
    lib=${2:-../../.pio/libdeps/t_beam_s3_1w/TinyGPSPlus/src}
    set -- gnss_quality
    # The settings mock defines portMUX in FreeRTOS.h.
    mkdir "$tmp/freertos"
    printf '#include "freertos/FreeRTOS.h"\n' > "$tmp/freertos/portmacro.h"
    "${CXX:-c++}" -std=c++17 -Os -DARDUINO -I../gnss_quality/mock -I"$lib" \
        -c "$lib/TinyGPS++.cpp" -o "$tmp/tinygps.o"
fi
build() {
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread \
        -I../config_save/adapter -I"$tmp" -I../../include -I../../src/config -I../../src/gnss \
        -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 $ppp \
        ../../src/config/persistence.cpp ../../src/config/serial_settings.cpp test.cpp "$@" -o "$tmp/test"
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
