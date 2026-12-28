#include "network/wifi_scan.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace fw::network {
namespace {

SemaphoreHandle_t scanMutex()
{
    static StaticSemaphore_t storage;
    static const SemaphoreHandle_t mutex = xSemaphoreCreateMutexStatic(&storage);
    return mutex;
}

} // namespace

ScanLease::ScanLease(uint32_t waitMs) : held_(xSemaphoreTake(scanMutex(), pdMS_TO_TICKS(waitMs)) == pdTRUE) {}

ScanLease::~ScanLease()
{
    if (held_)
        xSemaphoreGive(scanMutex());
}

} // namespace fw::network
