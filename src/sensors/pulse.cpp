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
#include "board/adc.h"
#include <Arduino.h>
#include <soc/gpio_struct.h>

using fw::sensor::Reading;
using fw::sensor::ReadingMode;
using fw::sensor::InitOutcome;

static portMUX_TYPE pulseMux = portMUX_INITIALIZER_UNLOCKED;
static RTC_DATA_ATTR volatile unsigned long cnt0, cnt1;

/* Count RPM Function - takes first timestamp and last timestamp,
number of pulses, and pulses per revolution */
int countRPM(int firstTime, int lastTime, int pulseTotal, int pulsePerRev)
{
    int timeDelta = (lastTime - firstTime); // lastTime - firstTime
    if (timeDelta <= 0)
    { // This means we've gotten something wrong
        return -1;
    }
    return ((60000 * (pulseTotal / pulsePerRev)) / timeDelta);
}

static bool sampleCounter(const Reading &reading, volatile unsigned long &counter)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (!reading.accepts(i))
            continue;

        if (!fw::board::availableForDigitalInput(reading.inputs.sensor[i].address))
            return false;

        // Pulses arriving during calibration belong to the next sample.
        portENTER_CRITICAL(&pulseMux);
        const unsigned long pulses = counter;
        counter = 0;
        portEXIT_CRITICAL(&pulseMux);

        if (reading.inputs.sensor[i].type == SENSOR_RAIN)
            reading.sample(i, pulses, ReadingMode::Accumulate);
        else
            reading.sample(i, pulses);
        break;
    }
    return true;
}

bool fw::sensor::readPulse(const Reading &reading, uint8_t port)
{
    return sampleCounter(reading, port == PORT_CNT_0 ? cnt0 : cnt1);
}

static void ARDUINO_ISR_ATTR pulse_ch0()
{
    portENTER_CRITICAL_ISR(&pulseMux);
    cnt0 = cnt0 + 1;
    portEXIT_CRITICAL_ISR(&pulseMux);
}

static void ARDUINO_ISR_ATTR pulse_ch1()
{
    portENTER_CRITICAL_ISR(&pulseMux);
    cnt1 = cnt1 + 1;
    portEXIT_CRITICAL_ISR(&pulseMux);
}

InitOutcome fw::sensor::initializePulse(const SensorInfo &sensor)
{
    if (!fw::board::availableForDigitalInput(sensor.address))
        return InitOutcome::Failed;
    pinMode(sensor.address, INPUT);
    attachInterrupt(sensor.address, sensor.port == PORT_CNT_0 ? pulse_ch0 : pulse_ch1, RISING);
    return InitOutcome::Attempted;
}
