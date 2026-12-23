#include <Arduino.h>
#include <esp_sleep.h>
#include "main.h"
#include "board/battery.h"
#include "board/analog_pins.h"
#include "board/battery_voltage.h"
#include "board/led.h"
#include "board/profile.h"
#include "board/power.h"
#include "board/battery_state.h"
#include "battery_state_internal.h"
#include "config_persistence.h"
#include "gnss/quality.h"
#include "position/gnss.h"
#include "app/restart.h"
#include "aprs/telemetry.h"
#include "aprs/tx.h"
#include "board/pmu_bus.h"
#include "board/power_state.h"
#include "config.h"
#include "display/runtime.h"
#include "radio/rest_claim.h"

char morse[50];
uint8_t morseState = 0;

namespace
{
enum class BatteryShutdown { None, PowerOff, DeepSleep };

constexpr BatteryShutdown batteryShutdown(float voltage)
{
    if (voltage < 3.0F)
        return BatteryShutdown::DeepSleep;
    if (voltage < 3.3F)
        return BatteryShutdown::PowerOff;
    return BatteryShutdown::None;
}

static_assert(batteryShutdown(3.0F) == BatteryShutdown::PowerOff, "Deep sleep threshold is exclusive");
static_assert(batteryShutdown(3.3F) == BatteryShutdown::None, "Power off threshold is exclusive");

// The battery does not wait for a radio that never ends: see restRadios().
void cutPower(BatteryShutdown shutdown)
{
    const bool deepSleep = shutdown == BatteryShutdown::DeepSleep;
    if (!deepSleep && !pwr_status)
        return; // Cut before, and the battery is still low.
    restRadios();
    darkenDisplay(deepSleep); // A panel on another supply would stay lit in the deep sleep.
    if (!fw::board::tryPowerOff({config.pwr_gpio, config.pwr_active}, fw::radio::RestClaim::unasked()))
        log_e("PowerOff PMU operation failed");
    if (deepSleep)
    {
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL); // No packet and no button: the battery is empty.
        esp_sleep_enable_timer_wakeup(600 * uS_TO_S_FACTOR);
        keepLostInSleep();
        keepTelemetryCounts();
        esp_deep_sleep_start();
    }
    // It is not known whether this pin feeds the radio. If it does, the setup fails, is
    // reported and repeated until the supply is back.
    releaseRadios();
}

// The morse letters of a buoy, and the power cut when its battery is empty.
void serviceBuoyBattery(bool batteryValid, float batteryVoltage)
{
    morseState++;
    // A Busy or Empty GNSS read (also no current SAT reading) skips the
    // satellite letter instead of flashing S0 or a stale count.
    bool morseReady = true;
    if (morseState == 1 && batteryValid)
    {
        sprintf(morse, "B%d", (int)(batteryVoltage * 100));
    }
    else if (morseState == 2)
    {
        sprintf(morse, "T%d", (int)(fw::board::ntcTemperature() * 100));
    }
    else if (morseState == 3)
    {
        fw::gnss::FixQuality quality{};
        morseReady = fw::gnss::captureFixQuality(quality) == fw::data::ReadStatus::Ok;
        if (morseReady)
            sprintf(morse, "S%d", static_cast<int>(quality.satellites));
    }
    else if (morseState > 5)
    {
        morseState = 0;
    }
    if (morseState > 0 && morseState < 4 && (morseState != 1 || batteryValid) && morseReady)
        flash_morse_text(morse, strlen(morse));

    // Use this maintenance sample even if another task publishes during Morse.
    if (batteryValid)
    {
        const BatteryShutdown shutdown = batteryShutdown(batteryVoltage);
        if (shutdown != BatteryShutdown::None)
            cutPower(shutdown);
    }
    fw::settings::service();
}
}

void serviceBattery()
{
    constexpr bool supported = FW_HAS_AXP2101 || fw::board::batteryAdcPin >= 0;
    fw::board::beginBatteryMaintenance(supported);
    if constexpr (!supported)
        return;
    float batteryVoltage = 0;
    [[maybe_unused]] const bool batteryValid = fw::board::measureBattery(fw::board::BatteryUse::Maintenance, batteryVoltage);
    if constexpr (fw::feature::buoy)
        serviceBuoyBattery(batteryValid, batteryVoltage);
}

void serviceBuoyHeartbeat()
{
    if constexpr (fw::feature::buoy)
    {
        // Owned by this heartbeat only. Another reader cannot consume its update.
        static fw::position::LocationCursor locationCursor;
        const auto battery = fw::board::batterySnapshot();
        fw::position::PositionSnapshot position{};
        const auto status = fw::gnss::capturePosition(position);
        // "GPS" means a new location commit since the previous heartbeat. A Busy
        // or Empty read reports no GPS this time and keeps the pending update.
        if (locationCursor.advance(status, position.value))
        {
            if (battery.voltage > 4.1F)
                sprintf(morse, "U "); // Bat Full & GPS
            else
                sprintf(morse, "I ");
        }
        else
        {
            if (battery.voltage > 4.1F)
                sprintf(morse, "A "); // Bat Full & NoGPS
            else
                sprintf(morse, "E ");
        }
        fw::settings::service();
        flash_morse_text(morse, strlen(morse));
        fw::settings::service();
    }
}
