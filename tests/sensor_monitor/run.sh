#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/sensor_monitor.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/display/screens"
cp mock/display/*.h "$tmp/display/"
cp ../../src/display/screens/sensors.cpp "$tmp/display/screens/"
python3 - "$tmp" <<'PY'
from pathlib import Path
import sys

web = Path("../../src/web/webservice.cpp").read_text()
start = web.index("[[gnu::noinline]]\nstatic void appendSensorMonitor(")
end = web.index("void handle_sensor(", start)
monitor = web.index("/************************ Sensor Monitor **************************/", end)
config = web.index("/************************ Sensor Config Mode **************************/", monitor)
assert "appendSensorMonitor(html, temp_buffer);" in web[monitor:config]
(Path(sys.argv[1]) / "monitor.inc").write_text(web[start:end])
PY
for layout in oled_small oled_wide tft; do
    case "$layout" in
        oled_small) set -- -DOLED -DSSD1306_72x40;;
        oled_wide) set -- -DOLED;;
        tft) set -- -DST7735_160x80;;
    esac
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror "$@" \
        -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie \
        -Imock -I"$tmp" -I../../include \
        test.cpp ../../src/sensors/monitor.cpp "$tmp/display/screens/sensors.cpp" -o "$tmp/test"
    "$tmp/test"
    echo "Sensor monitor $layout passed"
done
