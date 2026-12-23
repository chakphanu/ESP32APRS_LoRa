#include <Arduino.h>
#include <LibAPRSesp.h>
#include <esp_task_wdt.h>
#include "app/restart.h"
#include "config_persistence.h"

// Raised just before the firmware restarts itself. WiFi events and the network
// task stop touching the driver while the shutdown is in progress.
volatile bool systemRebootPending = false;

// A chip goes on sending when the ESP32 restarts, while the pins of the RF switch and of
// the supply fall back to inputs. 100 bytes take 4 s in LoRa SF12 at 125 kHz, the longest
// frame 9 s at CR 4/5. Slower ones and a radio that does not end are cut.
constexpr uint32_t radioWaitMs = 10000;

std::atomic<bool> radiosHeld{false};

void releaseRadios()
{
    radiosHeld = false;
    APRS_resume();
}

void restRadios()
{
    radiosHeld = true;
    const uint32_t start = millis();
    while (APRS_rest(RadioRest::Asleep) != RestAnswer::Resting)
    {
        if (millis() - start >= radioWaitMs)
        {
            log_e("A radio is still busy");
            return;
        }
        // The task of the web server is watched, with a limit of 5 s.
        if (esp_task_wdt_status(nullptr) == ESP_OK)
            esp_task_wdt_reset();
        delay(10);
    }
}

// Every self-initiated restart goes through here so the reason is visible in
// the log: esp_restart() itself prints nothing at the configured log level, so
// a bare esp_restart() looks like a random reboot.
void systemRestart(const char *reason)
{
    fw::settings::pauseForShutdown();
    log_e("System restart: %s", reason);
    systemRebootPending = true;
    restRadios();
    delay(200); // let the UART drain before the reset
    esp_restart();
}
