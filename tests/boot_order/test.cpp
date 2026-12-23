#include <Arduino.h>
#include <freertos/task.h>
#include <cassert>
#include <cstdio>

#include "board/boot_pin.h"
#include "board/gpio_isr.h"

struct { bool gnss_enable = false; int pwr_stanby_delay = 0; } config;
uint8_t curTab;

// The first attachInterrupt() installs the GPIO ISR service on its own core,
// which then serves every GPIO interrupt, the one of the radio too.
static int isrCore = -1;
static int core = 1; // setup() runs on core 1.
static void install() { if (isrCore < 0) isrCore = core; }

static int attached = 0;
void attachInterrupt(uint8_t pin, void (*handler)(), int) { assert(pin == BOOT_PIN && handler); install(); attached++; }
void detachInterrupt(uint8_t pin) { assert(pin == BOOT_PIN); attached--; }

static int setupTask, notified = 0;
BaseType_t xTaskCreatePinnedToCore(void (*task)(void *), const char *, uint32_t, void *arg, unsigned,
                                   TaskHandle_t *, BaseType_t pinned)
{
    const int caller = core;
    core = pinned;
    task(arg);
    core = caller;
    return pdPASS;
}
TaskHandle_t xTaskGetCurrentTaskHandle() { return &setupTask; }
void xTaskNotifyGive(TaskHandle_t task) { assert(task == &setupTask); notified++; }
uint32_t ulTaskNotifyTake(BaseType_t, uint32_t) { assert(notified == 1); return notified--; }
void vTaskDelete(TaskHandle_t task) { assert(!task); }

namespace fw { namespace power { void initActivity(uint32_t, int) {} } }
uint32_t millis() { return 0; }
void sendGnssBootCommand() {}
// A pulse sensor of taskSensor on core 1 may attach before taskAPRS sets up the radio.
void startBootTasks() { install(); }
void startEncoder() { if (FW_HAS_ENCODER) install(); }
void pinMode(int, int) {}
void initMaintenanceTimers() {}
void setEncoderPage(uint8_t) {}
namespace fw { namespace board { constexpr bool hasEncoder = FW_HAS_ENCODER; } }

#include "production.h"

int main()
{
    endOfSetup();
    // Core 1 where the encoder has it, and core 0 of taskAPRS otherwise.
    assert(isrCore == (FW_HAS_ENCODER ? 1 : 0));
    assert(attached == 0 && notified == 0);
    printf("boot_order: ok, encoder=%d\n", FW_HAS_ENCODER);
}
