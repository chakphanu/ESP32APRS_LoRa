"""Check power mode wiring and extract the firmware's task operations."""
from pathlib import Path
import re
import sys

project = Path(__file__).resolve().parents[2]
source = (project / 'src/main.cpp').read_text()
source = re.sub(r'//[^\n]*', '', source)
power = (project / 'src/app/power_lifecycle.cpp').read_text()
power = re.sub(r'//[^\n]*', '', power)
# The production coordinator's A/B/C lifecycle, task identity, power ordering,
# and stop rollback are exercised by tests/power_lifecycle/run.sh.
assert 'bool AprsIsLink::stopNetworkTask(' in (project / 'src/network/link.cpp').read_text()
network = (project / 'src/network/wifi.cpp').read_text()
network = re.sub(r'//[^\n]*', '', network).split('void taskNetwork(void *pvParameters)', 1)[1]
assert re.search(r'networkIdle = true;\s*vTaskDelay\(10 / portTICK_PERIOD_MS\);\s*'
                 r'while \(!networkIdle.exchange\(false\)\)\s*vTaskDelay\(1\);', network)
assert network.index('networkIdle.exchange(false)') < network.index('event_lastHeard(false)')
inputs = (project / 'src/app/input.cpp').read_text()
inputs = re.sub(r'//[^\n]*', '', inputs)
assert re.search(r'vTaskSuspend\(taskNetworkHandle\);\s*networkIdle = true;', inputs)
assert re.search(r'networkIdle = true;\s*vTaskResume\(taskNetworkHandle\);', inputs)
setup = source.split('void setup()\n{', 1)[1].split('\n}', 1)[0]
lifecycle = (project / 'src/app/task_lifecycle.cpp').read_text()
lifecycle = re.sub(r'//[^\n]*', '', lifecycle)
boot_tasks = re.search(r'^void startBootTasks\(\)\n\{.*?^\}', lifecycle, re.M | re.S).group()
assert source.count('startBootTasks();') == setup.count('startBootTasks();') == 1
assert lifecycle.count('startSensorTask();') == boot_tasks.count('startSensorTask();') == 1
assert source.count('startSensorTask();') == 0
assert power.count('startSensorTask();') == 1
assert boot_tasks.index('startNetworkTask();') < boot_tasks.index('startSensorTask();')
loop = source.split('void loop()\n{', 1)[1].split('\n}', 1)[0]
assert re.search(r'#ifndef BUOY\s+serviceInput\(\);\s+#endif', loop)
assert loop.rstrip().endswith('servicePowerLifecycle();')
header = (project / 'include/main.h').read_text()
sizes = re.findall(r'^#define STACK_TASK_SENSOR (\d+)', header, re.M)
assert sizes == ['3584', '3072']
with Path(sys.argv[1]).open('w') as out:
    print('#ifdef __XTENSA__\n#define STACK_TASK_SENSOR 3584\n#else\n#define STACK_TASK_SENSOR 3072\n#endif', file=out)
    for action in ['startSensorTask', 'stopSensorTask']:
        print(re.search(r'^(?:void|bool) ' + action + r'\(\)\n\{.*?^\}', lifecycle, re.M | re.S).group(), file=out)

# Run the real worker control flow and the actual runtime reset fields with
# deterministic driver barriers. Keep the production POST handoff unchanged.
sensor = (project / "src/sensors/sensor.cpp").read_text()
outdir = Path(sys.argv[1]).parent
worker = re.search(r"^void taskSensor\(void \*pvParameters\)\n\{.*?^\}", sensor, re.M | re.S).group()
(outdir / "worker.inc").write_text(worker + "\n")
reset = re.search(r"^void sensorInvalidate\(\)\n\{.*?^\}", sensor, re.M | re.S).group()
helpers = []
for name in ["resetChangedRows", "resetRuntime", "refreshInputs"]:
    helpers.append(re.search(r"^static (?:void|bool) " + name + r"\([^\n]*\)\n\{.*?^\}", sensor, re.M | re.S).group())
(outdir / "runtime.inc").write_text(reset + "\n" + "\n".join(helpers) + "\n")
web = (project / "src/web/webservice.cpp").read_text()
post = web.split("void handle_sensor(AsyncWebServerRequest *request)", 1)[1].split("void handle_", 1)[0]
assert "sensorInit(" not in post
assert post.count("fw::sensor::requestReset();") == 1
assert post.index("fw::sensor::requestReset();") < post.index("config.sensor[x].enable = false;")
assert post.index("config.sensor[x].enable = false;") < post.index("sendSaveResult(request, edit.save());")
publish = re.search(r"fw::sensor::requestReset\(\);", post).group()
save = re.search(r"sendSaveResult\(request, edit.save\(\)\);", post).group()
(outdir / "post.inc").write_text(publish + "\n" + save + "\n")
