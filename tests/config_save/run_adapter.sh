#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/config_persistence.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cp ../../include/config.h ../../include/sensor.h "$tmp/"
touch "$tmp/main.h"
python3 - "$tmp/restart.inc" <<'PY'
from pathlib import Path
import re
import sys

source = Path("../../src/main.cpp").read_text()
restart_source = Path("../../src/app/restart.cpp").read_text()
restart = re.search(r"^constexpr uint32_t radioWaitMs.*^void systemRestart\(const char \*reason\)\n\{.*?^\}", restart_source, re.M | re.S)
Path(sys.argv[1]).write_text(restart.group() + "\n")

# Check the order at the actual shutdown entry points. The dynamic guard
# tests cover slot ownership and early scope exit.
setup = source.split("void setup()\n{", 1)[1].split("void loop()\n{", 1)[0]
config_boot = Path("../../src/config/boot.cpp").read_text()
load_boot = re.search(r"^void loadBootConfiguration\(\)\n\{.*?^\}", config_boot, re.M | re.S).group()
assert load_boot.index("loadConfiguration(fw::config_paths::primaryFile, config)") < load_boot.index("saveConfiguration(fw::config_paths::primaryFile, config)")
assert load_boot.index("saveConfiguration(fw::config_paths::primaryFile, config)") < load_boot.index("fw::settings::initialize(")
assert setup.index("loadBootConfiguration();") < setup.index("startBootTasks();")
assert "xTaskCreatePinnedToCore(" not in setup
lifecycle = Path("../../src/app/task_lifecycle.cpp").read_text()
boot_tasks = re.search(r"^void startBootTasks\(\)\n\{.*?^\}", lifecycle, re.M | re.S).group()
assert "xTaskCreatePinnedToCore(" in boot_tasks
loop = source.split("void loop()\n{", 1)[1]
assert loop.lstrip().startswith("fw::settings::service();")
assert loop.index("serviceMaintenance();") < loop.index("serviceBuoyHeartbeat();")
assert loop.index("serviceBuoyHeartbeat();") < loop.index("vTaskDelay(10 / portTICK_PERIOD_MS);")
assert loop.index("vTaskDelay(10 / portTICK_PERIOD_MS);") < loop.index("serviceInput();") < loop.index("fw::product::serviceScreen();")
assert loop.index("fw::product::serviceScreen();") < loop.index("fw::product::serviceStorage();") < loop.index("servicePowerLifecycle();")
# tests/product checks that a product with a card gets serviceSdCard() as its storage service.
card = re.search(r"^void serviceSdCard\(\)\n\{(.*?)^\}", Path("../../src/storage/sd.cpp").read_text(), re.M | re.S).group(1)
assert re.findall(r"^    ([\w:]+)\(", card, re.M) == ["fw::settings::service", "checkSDCard", "fw::settings::service"]
maintenance = Path("../../src/app/maintenance.cpp").read_text()
assert maintenance.index("logTaskStacks();") < maintenance.index("serviceBattery();") < maintenance.index("updatePowerActivity();")
inputs = Path("../../src/app/input.cpp").read_text()
button_off = inputs.split("else if (curTab == 4)", 1)[1].split("else if (curTab == 6)", 1)[0]
assert "shutdownFromButton()" in button_off
power_lifecycle = Path("../../src/app/power_lifecycle.cpp").read_text()
button_entry = re.search(r"^bool shutdownFromButton\(\)\n\{.*?^\}", power_lifecycle, re.M | re.S).group()
assert "shutdownButton(settings," in button_entry
shutdown_pause = re.search(r"^class ShutdownPause\n\{.*?^\};", power_lifecycle, re.M | re.S).group()
assert "ShutdownPause() { fw::settings::pauseForShutdown(); }" in shutdown_pause
assert "~ShutdownPause() { fw::settings::resume(); }" in shutdown_pause
shutdown_button = re.search(r"^Reason shutdownButton\(.*?^\}", power_lifecycle, re.M | re.S).group()
assert shutdown_button.index("const ShutdownPause pause;") < shutdown_button.index("return finishShutdown(settings, rest);")
finish_shutdown = re.search(r"^Reason finishShutdown\(.*?^\}", power_lifecycle, re.M | re.S).group()
assert finish_shutdown.index("fw::board::tryPowerOff(settings.control, ") < finish_shutdown.index("esp_deep_sleep_start()")
button_wifi = inputs.split("else if (curTab == 6)", 1)[1].split("else if (curTab == 1)", 1)[0]
assert button_wifi.index("fw::settings::Pause") < button_wifi.index("networkIdle.exchange(false)")
assert button_wifi.index("networkIdle.exchange(false)") < button_wifi.index("vTaskSuspend(taskNetworkHandle)")
# The coordinator's Pause ownership and rollback are exercised dynamically
# by tests/power_lifecycle/run.sh.
PY
"${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -DBUOY -DHT_CT62 -DFW_BOARD=ht_ct62 -I../adc_battery/mock -iquote mock -I../../include \
    -I../power_lifecycle/mock buoy_test.cpp ../../src/board/battery.cpp ../../src/board/battery_voltage.cpp ../../src/board/battery_state.cpp -o "$tmp/buoy"
"$tmp/buoy"
for uart in 2 3; do
    psram=""
    if [ "$uart" = 3 ]; then
        psram="-DBOARD_HAS_PSRAM"
    fi
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -pthread -Iadapter -I"$tmp" -I../../include -I../../src/config \
        -DSOC_UART_NUM=$uart -DSOC_I2C_NUM=2 -DPPPOS -DOWN_BOARD -DFW_BOARD=own_board $psram \
        ../../src/config/persistence.cpp ../../src/config/serial_settings.cpp adapter/test.cpp -o "$tmp/test"
    for mode in success fallback no_slot no_mutex no_completion converted converted_unsaved factory_button kept_file; do
        timeout 10s "$tmp/test" "$mode"
    done
done
for chip in -DCONFIG_IDF_TARGET_ESP32 "-DCONFIG_IDF_TARGET_ESP32S3 -DCONFIG_SPIRAM_MODE_OCT"; do
    "${CXX:-c++}" -std=c++17 -Os -Wall -Wextra -Werror -Iboot/mock -Iadapter -I../../include -I../../src $chip \
        -DSOC_UART_NUM=3 -DSOC_I2C_NUM=2 ../../src/config/boot.cpp boot/test.cpp -o "$tmp/boot"
    "$tmp/boot"
done
../power_lifecycle/run.sh
