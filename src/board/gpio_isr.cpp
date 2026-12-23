#include "board/gpio_isr.h"
#include <Arduino.h>
#include "board/boot_pin.h" // After Arduino.h, which has its own BOOT_PIN.
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace fw::board
{
namespace
{
void ARDUINO_ISR_ATTR ignored() {}

// The boot button takes no interrupt, so an attach and detach there only installs
// the service. Through Arduino, which then does not try to install it again.
void install(void *caller)
{
    attachInterrupt(BOOT_PIN, ignored, RISING);
    detachInterrupt(BOOT_PIN);
    xTaskNotifyGive(static_cast<TaskHandle_t>(caller));
    vTaskDelete(nullptr);
}
}

void installGpioIsrService(int core)
{
    if (xTaskCreatePinnedToCore(install, "gpioIsr", 3072, xTaskGetCurrentTaskHandle(), 2,
                                nullptr, core) == pdPASS)
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    else
        log_e("GPIO interrupt core is not fixed");
}
}
