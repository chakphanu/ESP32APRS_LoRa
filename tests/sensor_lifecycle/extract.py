"""Check power mode wiring and extract the firmware's task operations."""
from pathlib import Path
import re
import sys

project = Path(__file__).resolve().parents[2]
source = (project / 'src/main.cpp').read_text()
source = re.sub(r'//[^\n]*', '', source)
power = (project / 'src/app/power_lifecycle.cpp').read_text()
power = re.sub(r'//[^\n]*', '', power)
mode_a = power.split('if (config.pwr_mode == MODE_A)', 1)[1].split('else if (config.pwr_mode == MODE_B)', 1)[0]
mode_b = power.split('else if (config.pwr_mode == MODE_B)', 1)[1].split('else if (config.pwr_mode == MODE_C)', 1)[0]
assert 'vTaskResume(taskSensorHandle)' not in mode_b, 'Mode B resumes a deleted sensor task'
assert mode_a.count('vTaskSuspend(taskSensorHandle)') == 1
assert mode_a.count('vTaskResume(taskSensorHandle)') == 1
for op in ['vTaskSuspend', 'vTaskResume']:
    assert re.search(r'if \(taskSensorHandle\)\s+' + op + r'\(taskSensorHandle\);', mode_a)
assert mode_a.index('vTaskSuspend(') < mode_a.index('PowerOff();')
assert mode_a.index('PowerOn();') < mode_a.index('vTaskResume(')
# When integrated with the APRS-IS session, a busy client defers sleep.
assert 'bool AprsIsLink::stopNetworkTask(' in (project / 'src/network/link.cpp').read_text()
before_stop = mode_b.split('stopSensorTask();', 1)[0]
# Only a network iteration with no outstanding resource may be stopped.
assert re.search(r'if \(taskNetworkHandle && !networkIdle\.exchange\(false\)\)\s*'
                 r'\{\s*save_act = true;\s*return;\s*\}\s*'
                 r'if \(!aprsClient\.stopNetworkTask\(taskNetworkHandle\)\)\s*'
                 r'\{\s*networkIdle = taskNetworkHandle != nullptr;\s*'
                 r'save_act = true;\s*return;\s*\}', before_stop)
network = (project / 'src/network/wifi.cpp').read_text()
network = re.sub(r'//[^\n]*', '', network).split('void taskNetwork(void *pvParameters)', 1)[1]
assert re.search(r'networkIdle = true;\s*vTaskDelay\(10 / portTICK_PERIOD_MS\);\s*'
                 r'while \(!networkIdle.exchange\(false\)\)\s*vTaskDelay\(1\);', network)
assert network.index('networkIdle.exchange(false)') < network.index('event_lastHeard(false)')
inputs = (project / 'src/app/input.cpp').read_text()
inputs = re.sub(r'//[^\n]*', '', inputs)
assert re.search(r'vTaskSuspend\(taskNetworkHandle\);\s*networkIdle = true;', inputs)
assert re.search(r'networkIdle = true;\s*vTaskResume\(taskNetworkHandle\);', inputs)
assert mode_b.count('stopSensorTask();') == mode_b.count('startSensorTask();') == 1
order = ['stopSensorTask();', 'PowerOff();', 'esp_light_sleep_start();',
         'PowerOn();', 'sensorInit(false);', 'startNetworkTask();', 'startSensorTask();']
offsets = [mode_b.index(item) for item in order]
assert offsets == sorted(offsets)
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
        print(re.search(r'^void ' + action + r'\(\)\n\{.*?^\}', lifecycle, re.M | re.S).group(), file=out)
