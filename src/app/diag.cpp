#include "diag.h"
#include "app/restart.h"
#include "app/task_stacks.h"
#include "system_stacks.h"

#include "main.h"
#include "app/tasks.h"
#include "core/chip.h"
#include <atomic>
#include <iterator>

namespace {
constexpr const char *stackNames[taskStackCount] = {"LOOP", "APRS", "NET", "SENSOR", "POLL", "GPS", "SERIAL"};
std::atomic<uint32_t> stackFree[taskStackCount], stackSize[taskStackCount];
} // namespace

TaskStack taskStack(unsigned index) { return {stackNames[index], stackFree[index], stackSize[index]}; }

uint32_t knownStackBytes()
{
    // The loop task is always there.
    uint32_t sum = getArduinoLoopTaskStackSize() + existingSystemStackBytes();
    const auto add = [&sum](TaskHandle_t task, uint32_t size) { sum += task ? size : 0; };
    add(taskAPRSHandle, STACK_TASK_APRS);
    add(taskNetworkHandle, STACK_TASK_NETWORK);
    add(taskSensorHandle, STACK_TASK_SENSOR);
    add(taskAPRSPollHandle, STACK_TASK_APRSPOLL);
    add(taskGPSHandle, STACK_TASK_GPS);
    add(taskSerialHandle, STACK_TASK_SERIAL);
    return sum;
}

// Minimum free stack (in bytes) each task has ever had. ESP-IDF counts task
// stacks in bytes and uxTaskGetStackHighWaterMark() returns bytes as well, so
// a task whose value gets close to 0 is dangerously close to the canary.
// Aim for at least ~25% of STACK_TASK_* still free at the worst moment.
void logTaskStacks()
{
    struct
    {
        TaskHandle_t handle;
        uint32_t size;
    } tasks[] = {
        {xTaskGetCurrentTaskHandle(), getArduinoLoopTaskStackSize()},
        {taskAPRSHandle, STACK_TASK_APRS},
        {taskNetworkHandle, STACK_TASK_NETWORK},
        {taskSensorHandle, STACK_TASK_SENSOR},
        {taskAPRSPollHandle, STACK_TASK_APRSPOLL},
        {taskGPSHandle, STACK_TASK_GPS},
        {taskSerialHandle, STACK_TASK_SERIAL},
    };
    static_assert(std::size(tasks) == taskStackCount);

    char line[224];
    const char *arch = fw::chip::xtensa ? "XTENSA" : "RISC-V";
    int len = snprintf(line, sizeof(line), "Stack free/total (byte) [%s]:", arch);
    for (size_t i = 0; i < sizeof(tasks) / sizeof(tasks[0]); i++)
    {
        if (tasks[i].handle == NULL)
        {
            stackSize[i] = 0;
            continue;
        }
        UBaseType_t freeBytes = uxTaskGetStackHighWaterMark(tasks[i].handle);
        stackFree[i] = freeBytes;
        stackSize[i] = tasks[i].size;
        if (len >= (int)sizeof(line) - 1)
            continue;
        len += snprintf(line + len, sizeof(line) - len, " %s=%u/%u", stackNames[i],
                        (unsigned int)freeBytes, (unsigned int)tasks[i].size);
        if (freeBytes < STACK_TASK_WARN)
            log_e("Stack almost full: %s free %u of %u byte", stackNames[i],
                  (unsigned int)freeBytes, (unsigned int)tasks[i].size);
    }
    log_d("%s", line);
}

void serviceSystemStacks()
{
    if (!systemStacksWanted())
        return;
    const TaskHandle_t ours[] = {xTaskGetCurrentTaskHandle(), taskAPRSHandle, taskNetworkHandle, taskSensorHandle,
                                 taskAPRSPollHandle, taskGPSHandle, taskSerialHandle};
    static_assert(std::size(ours) == taskStackCount);
    measureSystemStacks(ours, taskStackCount);
}

void logBootDiagnostics()
{
    log_d("Start ESP32APRS_LoRa V%s", VERSION);

    readStartCause();
    const unsigned heap = ESP.getFreeHeap();
    if (startAfterFault())
        log_e("Start after: %s, free heap %u byte", startCause(), heap);
    else
        log_i("Start after: %s, free heap %u byte", startCause(), heap);

    log_d("PSRAM: %s, size %u byte, free %u byte", psramFound() ? "found" : "NOT FOUND",
          (unsigned int)ESP.getPsramSize(), (unsigned int)ESP.getFreePsram());
    // Lets you confirm which firmware is actually running by comparing this
    // with the size of the .bin that was flashed.
    log_d("App size: %u byte, free sketch space %u byte",
          (unsigned int)ESP.getSketchSize(), (unsigned int)ESP.getFreeSketchSpace());
    // log_d("Push BOOT after 3 sec for Factory Default config.");

    // if (!EEPROM.begin(EEPROM_SIZE))
    // {
    //     log_d("failed to initialise EEPROM"); // delay(100000);
    // }
    // Check for corrupt configuration
    // ptr = (byte *)&config;
    // EEPROM.readBytes(1, ptr, sizeof(Configuration));
    // log_d("EEPROM Check %0Xh=%0Xh(%dByte)\n", EEPROM.read(0), chkSum, sizeof(Configuration));
    // if (EEPROM.read(0) != chkSum || EEPROM.read(0) == 0)
    // {
    //     log_d("CRC EEPROM Error!");
    //     log_d("Factory Default");
    //     defaultConfig();
    // }
}
