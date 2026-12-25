#include <Arduino.h>
#include <LibAPRSesp.h>
#include <cstdio>
#include <cstring>
#include <esp_system.h>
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
    noteRestart(reason);
    systemRebootPending = true;
    restRadios();
    delay(200); // let the UART drain before the reset
    esp_restart();
}

namespace {

char cause[sizeof(RestartNote::reason)] = "";
bool fault = false;

uint32_t checkOf(const char (&text)[sizeof(RestartNote::reason)])
{
    uint32_t hash = 2166136261u;
    for (const char c : text)
        hash = (hash ^ uint8_t(c)) * 16777619u;
    return hash;
}

} // namespace

void noteRestart(const char *reason)
{
    RestartNote note{};
    std::snprintf(note.reason, sizeof(note.reason), "%s", reason);
    note.check = checkOf(note.reason);
    restartNote = note;
}

void readStartCause()
{
    const RestartNote note = restartNote;
    restartNote = {}; // It counts for one start.
    const bool planned = note.check == checkOf(note.reason) && note.reason[0] && !note.reason[sizeof(note.reason) - 1];
    const esp_reset_reason_t reason = esp_reset_reason();
    const auto is = [](bool failed, const char *text) {
        fault = failed;
        std::snprintf(cause, sizeof(cause), "%s", text);
    };
    switch (reason)
    {
    case ESP_RST_POWERON: return is(false, "power on or reset button");
    case ESP_RST_EXT: return is(false, "reset pin");
    case ESP_RST_SW: return is(!planned, planned ? note.reason : "unknown software restart");
    case ESP_RST_DEEPSLEEP: return is(false, "wake from deep sleep");
    case ESP_RST_PANIC: return is(true, "crash");
    case ESP_RST_INT_WDT: return is(true, "crash (interrupt watchdog)");
    case ESP_RST_TASK_WDT: return is(true, "a task hung (watchdog)");
    case ESP_RST_WDT: return is(true, "watchdog");
    case ESP_RST_BROWNOUT: return is(true, "supply voltage too low");
    default: break;
    }
    fault = true;
    std::snprintf(cause, sizeof(cause), "unknown (code %d)", int(reason));
}

const char *startCause() { return cause; }
bool startAfterFault() { return fault; }
