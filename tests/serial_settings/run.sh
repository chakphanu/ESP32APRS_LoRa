#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d /tmp/serial_settings.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
cp ../../include/config.h ../../include/sensor.h "$tmp/"
cat > "$tmp/main.h" <<'MOCK'
#pragma once
#include "config.h"
#include "aprs/packet_type.h"
#define WIFI_AP_STA_FIX 3
#define WIFI_AP_FIX 1
struct MockEsp
{
    uint64_t getEfuseMac() const { return 1; }
};
inline MockEsp ESP;
MOCK

if [ "${1:-}" != boot_order ]; then
    for uart in 2 3; do
        ppp=""
        if [ "$uart" = 3 ]; then
            ppp="-DPPPOS"
        fi
        "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread \
            -I../config_save/adapter -I"$tmp" -I../../include -I../../src/config \
            -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 $ppp \
            ../../src/config/persistence.cpp ../../src/config/serial_settings.cpp test.cpp -o "$tmp/test"
        for mode in success no_mutex no_slot no_completion; do
            timeout 10s "$tmp/test" "$mode"
        done
    done
fi

python3 - "$tmp" <<'PY'
import re
from pathlib import Path
import sys

out = Path(sys.argv[1])
setup = Path("../../src/main.cpp").read_text().split("void setup()\n{", 1)[1].split("void loop()\n{", 1)[0]
calls = re.findall(
    r"(checkFactoryResetButton\(BootReason\)|reservePppUart\(\)|fw::settings::publishSerialSettings\(\)|initUarts\(\));",
    setup,
)
assert calls == [
    "checkFactoryResetButton(BootReason)",
    "reservePppUart()",
    "fw::settings::publishSerialSettings()",
    "initUarts()",
], calls
assert setup.index("initUarts();") < setup.index("startBootTasks();")
(out / "boot.inc").write_text("\n".join(call + ";" for call in calls) + "\n")
ppp = Path("../../src/network/ppp.cpp").read_text()
reserve = re.search(r"^void reservePppUart\(\)\n\{.*?^\}", ppp, re.M | re.S)
assert reserve
(out / "reserve.inc").write_text(reserve.group() + "\n")
inputs = Path("../../src/app/input.cpp").read_text()
reset = re.search(r"^void checkFactoryResetButton\(int BootReason\)\n\{.*?^\}", inputs, re.M | re.S)
assert reset
(out / "factory_reset.inc").write_text(reset.group() + "\n")
PY

# Compile the actual board defaults with just the hardware service stubs.
# The format strings in init.cpp have pre-existing format warnings.
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -Wno-format -pthread \
    -I../config_save/adapter -I"$tmp" -I../../include -I../../src \
    -DNAWS4 -DPPPOS -DRF2 -DMQTT -DCORE_DEBUG_LEVEL=4 -DARDUINO_USB_CDC_ON_BOOT=0 \
    -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 \
    ../../src/config/init.cpp ../../src/config/serial_settings.cpp boot.cpp -o "$tmp/boot"
"$tmp/boot"
