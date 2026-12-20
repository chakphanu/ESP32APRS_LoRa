#include <Arduino.h>
#include "app/restart.h"
#include "config_persistence.h"

// Every self-initiated restart goes through here so the reason is visible in
// the log: esp_restart() itself prints nothing at the configured log level, so
// a bare esp_restart() looks like a random reboot.
void systemRestart(const char *reason)
{
    fw::settings::pauseForShutdown();
    log_e("System restart: %s", reason);
    systemRebootPending = true;
    delay(200); // let the UART drain before the reset
    esp_restart();
}
