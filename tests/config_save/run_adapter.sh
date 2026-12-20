#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d /tmp/config_persistence.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
cp ../../include/config.h ../../include/sensor.h "$tmp/"
touch "$tmp/main.h"
python3 - "$tmp/restart.inc" "$tmp/buoy.inc" <<'PY'
from pathlib import Path
import re
import sys

source = Path("../../src/main.cpp").read_text()
restart_source = Path("../../src/app/restart.cpp").read_text()
restart = re.search(r"^void systemRestart\(const char \*reason\)\n\{.*?^\}", restart_source, re.M | re.S)
Path(sys.argv[1]).write_text(restart.group() + "\n")

# Check the order at the actual shutdown entry points. The dynamic guard
# tests cover slot ownership and early scope exit.
setup = source.split("void setup()\n{", 1)[1].split("void loop()\n{", 1)[0]
config_boot = Path("../../src/config/boot.cpp").read_text()
load_boot = re.search(r"^void loadBootConfiguration\(\)\n\{.*?^\}", config_boot, re.M | re.S).group()
assert load_boot.index("loadConfiguration(fw::config_paths::primaryFile, config)") < load_boot.index("saveConfiguration(fw::config_paths::primaryFile, config)")
assert load_boot.index("saveConfiguration(fw::config_paths::primaryFile, config)") < load_boot.index("fw::settings::initialize()")
assert setup.index("loadBootConfiguration();") < setup.index("startBootTasks();")
assert "xTaskCreatePinnedToCore(" not in setup
lifecycle = Path("../../src/app/task_lifecycle.cpp").read_text()
boot_tasks = re.search(r"^void startBootTasks\(\)\n\{.*?^\}", lifecycle, re.M | re.S).group()
assert "xTaskCreatePinnedToCore(" in boot_tasks
loop = source.split("void loop()\n{", 1)[1]
assert loop.lstrip().startswith("fw::settings::service();")
assert loop.index("serviceMaintenance();") < loop.index("serviceBuoyHeartbeat();")
assert loop.index("serviceBuoyHeartbeat();") < loop.index("vTaskDelay(10 / portTICK_PERIOD_MS);")
assert loop.index("vTaskDelay(10 / portTICK_PERIOD_MS);") < loop.index("serviceInput();") < loop.index("serviceDisplay();")
assert loop.index("serviceDisplay();") < loop.index("checkSDCard();") < loop.index("servicePowerLifecycle();")
maintenance = Path("../../src/app/maintenance.cpp").read_text()
assert maintenance.index("logTaskStacks();") < maintenance.index("serviceBattery();") < maintenance.index("updatePowerActivity();")
battery = Path("../../src/board/battery.cpp").read_text()
buoy = battery.split("#elif defined(BUOY)", 1)[1].split("#endif", 1)[0]
Path(sys.argv[2]).write_text(buoy)
inputs = Path("../../src/app/input.cpp").read_text()
button_off = inputs.split("else if (curTab == 4)", 1)[1].split("else if (curTab == 6)", 1)[0]
assert button_off.index("fw::settings::pauseForShutdown()") < button_off.index("esp_deep_sleep_start()")
button_wifi = inputs.split("else if (curTab == 6)", 1)[1].split("else if (curTab == 1)", 1)[0]
assert button_wifi.index("fw::settings::Pause") < button_wifi.index("networkIdle.exchange(false)")
assert button_wifi.index("networkIdle.exchange(false)") < button_wifi.index("vTaskSuspend(taskNetworkHandle)")
power = Path("../../src/app/power_lifecycle.cpp").read_text()
mode_b = power.split("else if (config.pwr_mode == MODE_B)", 1)[1].split("else if (config.pwr_mode == MODE_C)", 1)[0]
assert mode_b.index("fw::settings::Pause") < mode_b.index("networkIdle.exchange(false)")
assert mode_b.index("networkIdle.exchange(false)") < mode_b.index("aprsClient.stopNetworkTask")
assert mode_b.index("aprsClient.stopNetworkTask") < mode_b.index("esp_light_sleep_start()")
mode_c = power.split("else if (config.pwr_mode == MODE_C)", 1)[1]
assert mode_c.index("fw::settings::Pause") < mode_c.index("PowerOff()") < mode_c.index("esp_deep_sleep_start()")
PY
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -I"$tmp" buoy_test.cpp -o "$tmp/buoy"
"$tmp/buoy"
for uart in 2 3; do
    psram=""
    if [ "$uart" = 3 ]; then
        psram="-DBOARD_HAS_PSRAM"
    fi
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread -Iadapter -I"$tmp" -I../../include -I../../src/config \
        -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 -DPPPOS $psram \
        ../../src/config/persistence.cpp adapter/test.cpp -o "$tmp/test"
    for mode in success fallback no_slot no_mutex no_completion; do
        timeout 10s "$tmp/test" "$mode"
    done
done
