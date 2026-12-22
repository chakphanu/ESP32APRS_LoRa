#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/sensor_monitor.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/display/screens"
cp mock/display/*.h "$tmp/display/"
cp ../../src/display/screens/sensors.cpp "$tmp/display/screens/"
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
