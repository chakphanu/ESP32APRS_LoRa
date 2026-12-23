#!/bin/sh
set -eu
cd "$(dirname "$0")"
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
for variant in SSD1306 SSD1306_72x40 SH1106; do
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Wno-sign-compare -DOLED -D"$variant" -DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme \
        -Imock -I../../include -I../../src \
        test.cpp ../../src/display/boot.cpp ../../src/display/runtime.cpp ../../src/display/panel_state.cpp ../../src/display/driver.cpp ../../src/display/warning.cpp ../../src/display/screens/system.cpp -o "$temp/test"
    for scenario in denied disabled boot_ok fail_begin wrong_wire page_retry system_page restore_boot restore_rail popups popup_denied popup_skipped button box rest darken switched_by_owner switched_off insecure; do
        "$temp/test" "$scenario"
    done
done
for variant in ST7735_160x80 NV3022B3; do
    set -- -DST7735_160x80
    if [ "$variant" = NV3022B3 ]; then
        set -- "$@" -DNV3022B3
    fi
    # Both TFT profiles must keep rendering when I2C acquisition is forbidden.
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Wno-sign-compare -Wno-unused-parameter "$@" -DT_BEAM_S3_SUPREME -DFW_BOARD=t_beam_s3_supreme \
        -Imock -I../../include -I../../src \
        test.cpp ../../src/display/boot.cpp ../../src/display/runtime.cpp ../../src/display/panel_state.cpp ../../src/display/driver.cpp ../../src/display/warning.cpp ../../src/display/screens/system.cpp -o "$temp/test"
    "$temp/test" "$variant"
done
# A board without a display has no driver, so the start must not need anything of it.
"${CXX:-c++}" -std=c++17 -DOWN_BOARD -DFW_BOARD=own_board -Imock -I../../include -I../../src -c ../../src/display/boot.cpp -o "$temp/boot.o"
"${CXX:-c++}" -std=c++17 -DOWN_BOARD -DFW_BOARD=own_board -Imock -I../../include -I../../src -c ../../src/display/warning.cpp -o "$temp/warning.o"
cat > "$temp/plain.cpp" <<'CPP'
#include "main.h"
#include "display/runtime.h"
Configuration config;
unsigned long millis() { return 0; }
void delay(unsigned long) {}
void LED_Status(int, int, int) {}
int main()
{
    initBootDisplay(0);
    finishBootDisplay();
}
CPP
"${CXX:-c++}" -std=c++17 -DOWN_BOARD -DFW_BOARD=own_board -Imock -I../../include -I../../src "$temp/plain.cpp" "$temp/boot.o" "$temp/warning.o" -o "$temp/plain"
"$temp/plain"
