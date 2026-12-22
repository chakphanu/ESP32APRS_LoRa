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
#include "board/battery_voltage.h"

#ifdef TTGO_T_Beam_S3_SUPREME_V3
#include "board/pmu_bus.h"
#endif

bool fw::sensor::readBattery(const Reading &reading)
{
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
            float volts;
            if (!fw::board::measureBattery(fw::board::BatteryUse::Sensor, volts) ||
                !reading.publish(i, Measured::volt(volts)))
                return false;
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
