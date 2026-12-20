#include "diag.h"

#include "main.h"
#include "app/tasks.h"

// Minimum free stack (in bytes) each task has ever had. ESP-IDF counts task
// stacks in bytes and uxTaskGetStackHighWaterMark() returns bytes as well, so
// a task whose value gets close to 0 is dangerously close to the canary.
// Aim for at least ~25% of STACK_TASK_* still free at the worst moment.
void logTaskStacks()
{
    struct
    {
        const char *name;
        TaskHandle_t handle;
        uint32_t size;
    } tasks[] = {
        {"LOOP", xTaskGetCurrentTaskHandle(), getArduinoLoopTaskStackSize()},
        {"APRS", taskAPRSHandle, STACK_TASK_APRS},
        {"NET", taskNetworkHandle, STACK_TASK_NETWORK},
        {"SENSOR", taskSensorHandle, STACK_TASK_SENSOR},
        {"POLL", taskAPRSPollHandle, STACK_TASK_APRSPOLL},
        {"GPS", taskGPSHandle, STACK_TASK_GPS},
        {"SERIAL", taskSerialHandle, STACK_TASK_SERIAL},
    };

    char line[224];
#if defined(__XTENSA__)
    const char *arch = "XTENSA";
#else
    const char *arch = "RISC-V";
#endif
    int len = snprintf(line, sizeof(line), "Stack free/total (byte) [%s]:", arch);
    for (size_t i = 0; i < sizeof(tasks) / sizeof(tasks[0]); i++)
    {
        if (tasks[i].handle == NULL || len >= (int)sizeof(line) - 1)
            continue;
        UBaseType_t freeBytes = uxTaskGetStackHighWaterMark(tasks[i].handle);
        len += snprintf(line + len, sizeof(line) - len, " %s=%u/%u", tasks[i].name,
                        (unsigned int)freeBytes, (unsigned int)tasks[i].size);
        if (freeBytes < STACK_TASK_WARN)
            log_e("Stack almost full: %s free %u of %u byte", tasks[i].name,
                  (unsigned int)freeBytes, (unsigned int)tasks[i].size);
    }
    log_d("%s", line);
}

void logBootDiagnostics()
{
    log_d("Start ESP32APRS_LoRa V%s", VERSION);

    // Reset diagnostics: a plain software restart (esp_restart) prints nothing,
    // so log why the chip came back up.
    switch (esp_reset_reason())
    {
    case ESP_RST_POWERON:
        log_d("Reset reason: power-on, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_SW:
        log_d("Reset reason: software restart, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_PANIC:
        log_e("Reset reason: panic, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_INT_WDT:
        log_e("Reset reason: interrupt watchdog, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_TASK_WDT:
        log_e("Reset reason: task watchdog, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_WDT:
        log_e("Reset reason: watchdog, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_BROWNOUT:
        log_e("Reset reason: brownout, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_DEEPSLEEP:
        log_d("Reset reason: deep sleep wake, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    default:
        log_d("Reset reason: %d, free heap %u byte", (int)esp_reset_reason(), (unsigned int)ESP.getFreeHeap());
        break;
    }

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
    // uint8_t chkSum = checkSum(ptr, sizeof(Configuration));
    // log_d("EEPROM Check %0Xh=%0Xh(%dByte)\n", EEPROM.read(0), chkSum, sizeof(Configuration));
    // if (EEPROM.read(0) != chkSum || EEPROM.read(0) == 0)
    // {
    //     log_d("CRC EEPROM Error!");
    //     log_d("Factory Default");
    //     defaultConfig();
    // }
}
