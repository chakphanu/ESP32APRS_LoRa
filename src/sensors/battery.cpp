/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "local_inputs.h"
#include "board/battery_state.h"
#include "board/adc.h"

#ifdef TTGO_T_Beam_S3_SUPREME_V3
#include "board/pmu_bus.h"
#endif

bool fw::sensor::readBattery(const Reading &reading)
{
#if defined(T_BEAM_S3_1W) && !defined(TTGO_T_Beam_S3_SUPREME_V3)
    // The maintenance loop owns the physical read. Use one value per ticket.
    const auto battery = fw::board::batterySnapshot();
#endif
    bool hasTargets = false;
    bool hasEligibleRows = false;
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (!reading.accepts(i))
            continue;
        hasTargets = true;
        if (!reading.canSample(i))
            continue;
        hasEligibleRows = true;
        if (reading.inputs.sensor[i].type == SENSOR_BAT_VOLTAGE)
        {
#ifdef TTGO_T_Beam_S3_SUPREME_V3
            uint16_t millivolts;
            if (!fw::board::readPmuBattery(&millivolts, nullptr)) return false;
            const float voltage = (double)millivolts / 1000;
            if (!reading.publish(i, Measured::volt(voltage)))
                return false;
            fw::board::publishSensorVoltage(voltage);
#elif defined(T_BEAM_S3_1W)
            if (!reading.publish(i, Measured::volt(battery.voltage)))
                return false;
#elif defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS) || defined(APRS_LORA_HT) || defined(BUOY)
            uint32_t millivolts;
            if (!fw::board::readBatteryMillivolts(fw::board::BatteryUse::Sensor, millivolts))
                return false;
#if defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS)
            const float voltage = double(millivolts) / 204.08F;
            if (!reading.publish(i, Measured::volt(voltage + 0.285F)))
                return false;
            fw::board::publishSensorVoltage(voltage);
#else
            const float voltage = double(millivolts) / 595.24F;
            if (!reading.publish(i, Measured::volt(voltage)))
                return false;
            fw::board::publishSensorVoltage(voltage);
#endif
#endif
        }
        else if (reading.inputs.sensor[i].type == SENSOR_BAT_PERCENT)
        {
#ifdef TTGO_T_Beam_S3_SUPREME_V3
            int percent;
            if (!fw::board::readPmuBattery(nullptr, &percent)) return false;
            if (!reading.publish(i, Measured::percent(percent)))
                return false;
#endif
        }
    }
    // A valid legacy request can have no targets, or only peer recipients.
    // A request whose targets are all stale or resolved cannot publish.
    return !hasTargets || hasEligibleRows;
}
