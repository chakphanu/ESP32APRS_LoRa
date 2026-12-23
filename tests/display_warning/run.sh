#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
gfx="../../lib/Adafruit GFX Library"
for panel in "-DOWN_BOARD -DFW_BOARD=own_board -DOLED" "-DOWN_BOARD -DFW_BOARD=own_board -DOLED -DSSD1306_72x40" "-DST7735_160x80 -DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker"; do
    "${CXX:-c++}" -DARDUINO=10819 -std=gnu++17 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -w $panel \
        -Imock -I../popup/mock -I"$gfx" -I../../include -I../../src/display \
        test.cpp ../../src/display/warning.cpp "$gfx/Adafruit_GFX.cpp" -o "$tmp/test"
    "$tmp/test"
done
