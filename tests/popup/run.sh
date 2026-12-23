#!/bin/sh
# Compare the popups on each panel with their recorded output. After an intended
# change, check the difference and store the new output with: sh run.sh --record
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
build() {
    panel=$1
    shift
    flags="-DARDUINO=10819 -std=gnu++17 -g -O1 -funsigned-char -fsanitize=address,undefined -fno-sanitize-recover=all"
    "${CXX:-c++}" $flags -w -Imock -I"../../lib/Adafruit GFX Library" "$@" \
        -c "../../lib/Adafruit GFX Library/Adafruit_GFX.cpp" -o "$tmp/$panel-gfx.o"
    "${CXX:-c++}" $flags -w -Imock -I"../../lib/Adafruit GFX Library" -I../../include "$@" \
        -c ../../src/display/fonts.cpp -o "$tmp/$panel-fonts.o"
    "${CXX:-c++}" $flags -Wall -Wextra -Werror -ftrivial-auto-var-init=pattern \
        -Imock -isystem "../../lib/Adafruit GFX Library" -I../../include -I../../src/display "$@" \
        test.cpp ../../src/display/popup*.cpp ../../src/display/compass.cpp ../../src/display/icons.cpp \
        ../../src/aprs/parse_*.cpp ../../src/aprs/telemetry_owner.cpp ../../src/aprs/phg.cpp "$tmp/$panel-gfx.o" "$tmp/$panel-fonts.o" \
        -o "$tmp/$panel"
    "$tmp/$panel" packets.txt > "$tmp/$panel.txt"
}
build oled -DOWN_BOARD -DFW_BOARD=own_board -DOLED &
oled=$!
build small -DOWN_BOARD -DFW_BOARD=own_board -DOLED -DSSD1306_72x40 &
small=$!
build tft -DST7735_160x80 -DHELTEC_HTIT_TRACKER -DFW_BOARD=heltec_tracker &
tft=$!
failed=
wait $oled || failed=1
wait $small || failed=1
wait $tft || failed=1
[ -z "$failed" ]
for panel in oled small tft; do
    if [ "${1:-}" = --record ]; then
        cp "$tmp/$panel.txt" "expected-$panel.txt"
    else
        diff -u "expected-$panel.txt" "$tmp/$panel.txt"
    fi
done
echo "Popups match on all panels"
