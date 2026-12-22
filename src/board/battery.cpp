#include <Arduino.h>
#include <esp_sleep.h>
#include "main.h"
#include "board/battery.h"
#include "board/adc.h"
#include "board/led.h"
#include "board/pmu_bus.h"
#include "board/power.h"
#include "board/battery_state.h"
#include "battery_state_internal.h"
#include "config_persistence.h"
#include "gnss/quality.h"
#include "position/gnss.h"

char morse[50];
uint8_t morseState = 0;

#ifdef BUOY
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
}
#endif

void serviceBattery()
{
#if FW_BOARD_HAS_AXP2101
    fw::board::beginBatteryMaintenance(true);
    uint16_t millivolts;
    if (fw::board::readPmuBattery(&millivolts, nullptr))
        fw::board::publishMaintenanceVoltage((double)millivolts / 1000);
#elif defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS) || defined(APRS_LORA_HT) || defined(T_BEAM_S3_1W) || defined(BUOY)
    fw::board::beginBatteryMaintenance(true);
    uint32_t millivolts = 0;
    const bool batteryValid = fw::board::readBatteryMillivolts(fw::board::BatteryUse::Maintenance, millivolts);
#if defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS)
    const float batteryVoltage = (double)millivolts / 201.15357F;
#elif defined(APRS_LORA_HT)
    const float batteryVoltage = (double)millivolts / 595.24F;
#elif defined(T_BEAM_S3_1W)
    const float batteryVoltage = (double)millivolts / 333.289F;
#elif defined(BUOY)
    const float batteryVoltage = (double)millivolts * 0.0028F;
#endif
    if (batteryValid)
        fw::board::publishMaintenanceVoltage(batteryVoltage);
#ifdef BUOY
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
        {
            PowerOff();
            if (shutdown == BatteryShutdown::DeepSleep)
            {
                esp_sleep_enable_timer_wakeup(600 * uS_TO_S_FACTOR);
                esp_deep_sleep_start();
            }
        }
    }
    fw::settings::service();
#endif
#else
    fw::board::beginBatteryMaintenance(false);
#endif
}

#ifdef BUOY
void serviceBuoyHeartbeat()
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
#endif
