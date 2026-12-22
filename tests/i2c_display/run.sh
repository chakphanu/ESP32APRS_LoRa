#!/bin/sh
set -eu
cd "$(dirname "$0")"
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
for variant in SSD1306 SSD1306_72x40 SH1106; do
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Wno-sign-compare -DOLED -D"$variant" -DT_BEAM_S3_SUPREME \
        -Imock -I../../include -I../../src -I../../lib/Queue/src \
        test.cpp ../../src/display/boot.cpp ../../src/display/runtime.cpp ../../src/display/driver.cpp ../../src/display/warning.cpp ../../src/display/screens/system.cpp -o "$temp/test"
    for scenario in denied disabled boot_ok fail_begin wrong_wire traffic page_retry system_page restore_boot restore_rail popup_page popup_restore popup_denied popup_filtered popup_skipped popup_manual popup_tx insecure; do
        "$temp/test" "$scenario"
    done
done
for variant in ST7735_160x80 NV3022B3; do
    set -- -DST7735_160x80
    if [ "$variant" = NV3022B3 ]; then
        set -- "$@" -DNV3022B3
    fi
    # Both TFT profiles must keep rendering when I2C acquisition is forbidden.
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Wno-sign-compare -Wno-unused-parameter "$@" -DT_BEAM_S3_SUPREME \
        -Imock -I../../include -I../../src -I../../lib/Queue/src \
        test.cpp ../../src/display/boot.cpp ../../src/display/runtime.cpp ../../src/display/driver.cpp ../../src/display/warning.cpp ../../src/display/screens/system.cpp -o "$temp/test"
    "$temp/test" "$variant"
done
