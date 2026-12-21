/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#if defined(T_BEAM_S3_1W)
#include "sensor.h"
#include "local_inputs.h"
#include "ntc.h"
#include "board/battery_state.h"
#include "board/adc.h"
#include "board/analog_pins.h"
#include <Arduino.h>

/*
 * Cooling fan control (T-Beam-1W only).
 *
 * Schematic: GPIO41 -> gate of Q1 (AO3400 N-MOSFET, 10k pull-down) switching
 * the fan return; the NTC (NCP18XH103F03RB, 10k, B25/50 = 3380 K) sits between
 * 3V3 and GPIO14 with a 10k pull-down, so the ADC voltage rises with the
 * temperature.
 */
#define FAN_PWM_PIN 41
#define FAN_PWM_FREQ 1000 // above the audible range
#define FAN_PWM_BITS 8     // 0..255 duty
#define FAN_TEMP_START_C 40.0F // start blowing above this temperature
#define FAN_TEMP_STOP_C 35.0F  // hysteresis: keep running until it cools below
#define FAN_TEMP_FULL_C 60.0F  // full speed at this temperature
#define FAN_DUTY_IDLE 25       // % kept while cooling down (most fans stall below)

static bool fanRunning = false;
static uint8_t fanDutyPct = 0; // last applied duty in percent (0..100)
static float fanTempC = 0.0F;
static unsigned long fanNextRead = 0;

float getFanTemperature()
{
    return fanTempC;
}

uint8_t getFanDuty()
{
    return fanDutyPct;
}

static void fanSetDutyPct(uint8_t pct)
{
    const uint32_t duty = ((uint32_t)pct * ((1U << FAN_PWM_BITS) - 1)) / 100U;
    ledcWrite(FAN_PWM_PIN, duty);
    //log_d("Fan duty: %u%% -> %u/%u", (unsigned)pct, (unsigned)duty, (1U << FAN_PWM_BITS) - 1);
}

// Stops the fan (power save / sleep).
void fanStop()
{
    fanRunning = false;
    fanDutyPct = 0;
    ledcWrite(FAN_PWM_PIN, 0);
    //log_d("Fan stopped.");
}

// Reads the NTC and updates the fan speed; call it from taskSensor().
void fanTask()
{
    if (millis() < fanNextRead)
        return;
    fanNextRead = millis() + 1000;

    uint32_t mv;
    if (!fw::board::readAdcMillivolts(fw::board::fanAdcPin, mv))
        return;
    /* An open (3V3) or shorted (0V) probe would read like an extreme
       temperature - keep the fan off instead of running it flat out. */
    if (mv < 50 || mv > 3250)
        return;

    fanTempC = (float)getTempNTC(mv); // offset to match the module temperature
    fw::board::publishNtcTemperature(fanTempC);

    uint8_t pct = 0;
    if (fanTempC >= FAN_TEMP_FULL_C)
    {
        pct = 100;
    }
    else if (fanTempC >= FAN_TEMP_START_C)
    {
        const float ratio = (fanTempC - FAN_TEMP_START_C) / (FAN_TEMP_FULL_C - FAN_TEMP_START_C);
        pct = (uint8_t)(FAN_DUTY_IDLE + ratio * (100 - FAN_DUTY_IDLE));
    }
    else if (fanRunning && fanTempC > FAN_TEMP_STOP_C)
    {
        pct = FAN_DUTY_IDLE; // hysteresis: gentle airflow until the module cools down
    }

    if (pct != fanDutyPct)
    {
        fanDutyPct = pct;
        if(pct < 50 && !fanRunning)
        {
            if(pct > FAN_DUTY_IDLE){
                fanSetDutyPct(100);
                delay(500); // give the fan a moment to start spinning before setting the actual duty
                fanRunning = true;
            }
        }
        if(pct <= FAN_DUTY_IDLE){
            fanStop();
        }else{
            fanRunning = true;
            fanSetDutyPct(pct);
            log_d("Fan: %.1fC -> %u%%", fanTempC, (unsigned)pct);
        }
    }
}

void fw::sensor::fanInit()
{
    ledcAttach(FAN_PWM_PIN, FAN_PWM_FREQ, FAN_PWM_BITS);
    ledcWrite(FAN_PWM_PIN, 0);
    fanNextRead = 0;
}
#endif
