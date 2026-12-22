#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d /tmp/web_config.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
cp ../../include/config.h ../../include/sensor.h "$tmp/"
# The test has its own request type.
touch "$tmp/main.h" "$tmp/ESPAsyncWebServer.h"
python3 - "$tmp" <<'PY'
from pathlib import Path
import re
import sys

source = Path("../../src/web/webservice.cpp").read_text()
out = Path(sys.argv[1])
# Compile the actual submit paths without the unrelated large GET renderers.
for arg in ("commitRadio", "commitRadio1", "commitWiFiAP", "commitWiFiClient",
            "commitLOG", "commitDISP", "commitGNSS", "updateTimeZone", "updateTimeNtp",
            "Factory", "LoadCFG"):
    branch = re.search(r'^\t(?:else )?if \(request->hasArg\("' + arg +
                       r'"\)\)\n\t\{.*?^\t\}', source, re.M | re.S)
    assert branch, arg
    (out / (arg + ".inc")).write_text(branch.group().replace("else if", "if", 1))
helper = re.search(r'^static void sendSaveResult\(.*?^\}', source, re.M | re.S)
assert helper
(out / "sendSaveResult.inc").write_text(helper.group())
factory = re.search(r'^void handle_default\(.*?^\}', source, re.M | re.S)
assert factory
(out / "handleDefault.inc").write_text(factory.group())
route = re.search(r'^\tasync_server\.on\("/default",.*?\}\);', source, re.M | re.S)
assert route
(out / "defaultRoute.inc").write_text(route.group())
digi = re.search(r'^\tif \(request->hasArg\("commitDIGI"\)\)\n\t\{.*?^\t\}',
                 source, re.M | re.S)
assert digi
telemetry = re.search(r'^\t{3}for \(int x = 0; x < 5; x\+\+\)\n'
                      r'\t{3}\{.*?^\t{3}\}', digi.group(), re.M | re.S)
assert telemetry
(out / "digiTelemetry.inc").write_text(telemetry.group())
indices = []
for branch in re.finditer(r'^\t(?:else )?if \(request->hasArg\("([^"]+)"\)\)\n'
                          r'\t\{.*?^\t\}', source, re.M | re.S):
    if "fw::settings::Edit edit" in branch.group() or branch[1] == "updateTime":
        for loop in re.findall(r'for \([^;]+; i < request->args\(\); i\+\+\)', branch.group()):
            indices.append(loop + ' { static_assert(std::is_same_v<decltype(i), '
                           'decltype(request->args())>, "' + branch[1] + '"); }')
assert indices
(out / "indexTypes.inc").write_text("\n".join(indices))
text_source = Path("../../src/commands/text.cpp").read_text()
number = re.search(r'^boolean isValidNumber\(.*?^\}', text_source, re.M | re.S)
assert number
(out / "isValidNumber.inc").write_text(number.group())
main = Path("../../include/main.h").read_text()
definitions = re.findall(r'^#define (?:WIFI_AP_FIX|WIFI_STA_FIX|LOG_[A-Z]+) [^\n]+',
                         main, re.M)
(out / "main.h").write_text('#include "aprs/packet_type.h"\n' + "\n".join(definitions) + "\n")
PY
for uart in 2 3; do
    psram=""
    if [ "$uart" = 3 ]; then
        psram="-DBOARD_HAS_PSRAM"
    fi
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread \
        -I../config_save/adapter -I"$tmp" -I../../include -I../../src/config -I../../src/web \
        -DRF2 -DLOG_FILE -DST7735_LED_K_Pin=1 -DST7735_160x80 \
        -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 -DPPPOS $psram \
        ../../src/config/persistence.cpp ../../src/config/serial_settings.cpp ../../src/network/ntp.cpp test.cpp -o "$tmp/test"
    for mode in success no_mutex no_slot; do
        timeout 10s "$tmp/test" "$mode"
    done
done
