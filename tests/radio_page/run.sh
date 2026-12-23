#!/bin/sh
# The page of the display about the radio, on each kind of panel.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for panel in "-DOLED -DSSD1306" "-DOLED -DSSD1306_72x40" -DST7735_160x80; do
    # shellcheck disable=SC2086
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Wno-unused-variable -Wno-unused-but-set-variable $panel -DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme \
        -Imock -I../i2c_display/mock -I../../include -I../../src \
        test.cpp ../../src/display/screens/radio.cpp ../../src/display/power_text.cpp -o "$tmp/test"
    "$tmp/test"
done
echo "Radio page passed"
