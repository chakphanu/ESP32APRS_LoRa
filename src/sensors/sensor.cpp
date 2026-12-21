/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "sensor.h"
#include "devices.h"
#include "adc.h"
#include "board/power_state.h"
#include "board/adc.h"
#include "board/analog_pins.h"
#include <Arduino.h>
#include "gnss/task.h"
#include <TinyGPS++.h>
#include <soc/gpio_struct.h>
#include <ESPCPUTemp.h>
//#include <OneWire.h>
//#include <DallasTemperature.h>

//#include "DS18B20.h" // Digital Thermometer, 12bit
//#include "OneWireHub.h"

#ifdef TTGO_T_Beam_S3_SUPREME_V3
#include "board/pmu_bus.h"
#endif

using fw::sensor::Reading;
using fw::sensor::ReadingMode;
using fw::sensor::InitOutcome;

//OneWire *oneWire=NULL;
//DallasTemperature *ds1820;

// OneWireHub *oneWire=NULL;
// //auto hub = OneWireHub(pin_onewire);

// auto ds18b20 = DS18B20(DS18B20::family_code, 0x00, 0x00, 0xB2, 0x18, 0xDA,
//                        0x00); // DS18B20: 9-12bit, -55 -  +85 degC


SensorData sen[SENSOR_NUMBER];

static portMUX_TYPE pulseMux = portMUX_INITIALIZER_UNLOCKED;
static RTC_DATA_ATTR volatile unsigned long cnt0, cnt1;

#if defined(T_BEAM_S3_1W)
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
    TempNTC = fanTempC;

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

static void fanInit()
{
    ledcAttach(FAN_PWM_PIN, FAN_PWM_FREQ, FAN_PWM_BITS);
    ledcWrite(FAN_PWM_PIN, 0);
    fanNextRead = 0;
}
#endif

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

void fw::sensor::dumpSensorData(const SensorInputs &inputs)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (inputs.sensor[i].enable && sen[i].visable)
        {
            log_d("SENSOR#%d %s: %.1f %s\tAvg: %.1f %s", i+1, inputs.sensor[i].parm, sen[i].sample, inputs.sensor[i].unit, sen[i].average, inputs.sensor[i].unit);
        }
    }
}

bool fw::sensor::Reading::sample(int row, double raw, ReadingMode mode) const
{
    if (!accepts(row))
        return false;
    const auto &policy = inputs.sensor[row];
    return core_.apply(ticket_, row, policy.samplerate, policy.averagerate,
                       policy.eqns, mode, raw, millis());
}

bool fw::sensor::Reading::fail(int row) const
{
    return accepts(row) && core_.fail(ticket_, row, millis());
}

static bool getCPU_TEMP(const Reading &reading)
{
    ESPCPUTemp tempSensor;

    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (!reading.accepts(i))
            continue;
        if (tempSensor.begin())
        {
            float temperature = tempSensor.getTemp();
            reading.sample(i, (double)temperature);
        }
        else
        {
            log_d("CPU Temp Sensor not available");
            return false;
        }
    }
    return true;
}

static bool getBAT(const Reading &reading)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (!reading.accepts(i))
            continue;
        if (reading.inputs.sensor[i].type == SENSOR_BAT_VOLTAGE)
        {
#ifdef TTGO_T_Beam_S3_SUPREME_V3
            uint16_t millivolts;
            if (!fw::board::readPmuBattery(&millivolts, nullptr)) return false;
            VBat = (double)millivolts / 1000;
            reading.sample(i, VBat);
#elif defined(T_BEAM_S3_1W)
            // The maintenance loop already owns the physical battery read.
            reading.sample(i, VBat);
#elif defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS) || defined(APRS_LORA_HT) || defined(BUOY)
            uint32_t millivolts;
            if (!fw::board::readBatteryMillivolts(fw::board::BatteryUse::Sensor, millivolts))
                return false;
#if defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS)
            const float voltage = double(millivolts) / 204.08F;
            VBat = voltage;
            reading.sample(i, voltage + 0.285F);
#else
            const float voltage = double(millivolts) / 595.24F;
            VBat = voltage;
            reading.sample(i, voltage);
#endif
#endif
        }
        else if (reading.inputs.sensor[i].type == SENSOR_BAT_PERCENT)
        {
#ifdef TTGO_T_Beam_S3_SUPREME_V3
            int percent;
            if (!fw::board::readPmuBattery(nullptr, &percent)) return false;
            reading.sample(i, (double)percent);
#endif
        }
    }
    return true;
}

static bool getLOGIC(const Reading &reading)
{
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (!reading.accepts(i))
            continue;
        const auto pin = reading.inputs.sensor[i].address;
        if (!fw::board::availableForDigitalInput(pin))
            return false;
        double val = 0;
        if (digitalRead(pin))
            val = 1;
        reading.sample(i, val);
        break;
    }
    return true;
}

static bool getDS1820()
{
    return true;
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

static bool getSAT(const Reading &reading)
{
    if (reading.inputs.gnss_enable)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_SAT_NUM)
            {
                reading.sample(i, (double)gps.satellites.value()); // gps num
            }
            else if (reading.inputs.sensor[i].type == SENSOR_SAT_HDOP)
            {
                reading.sample(i, (double)gps.hdop.hdop()); // HDOP
            }
        }
        return true;
    }
    return false;
}

bool fw::sensor::readDevice(const Reading &reading)
{
    const int cfgIdx = reading.trigger();
    if (cfgIdx < 0 || cfgIdx >= SENSOR_NUMBER)
        return false;
    const auto &inputs = reading.inputs;
    uint8_t port = inputs.sensor[cfgIdx].port;
    switch (port)
    {
    case PORT_ADC:
        return readAdc(reading);
    case PORT_M701: case PORT_M702: case PORT_PZEM:
    case PORT_MODBUS_16: case PORT_MODBUS_32:
        return readModbusSensor(reading);
    case PORT_BME280_I2C0: case PORT_BME280_I2C1:
    case PORT_BMP280_I2C0: case PORT_BMP280_I2C1:
    case PORT_SI7021_I2C0: case PORT_SI7021_I2C1:
    case PORT_CCS811_I2C0: case PORT_CCS811_I2C1:
    case PORT_INA219_I2C0: case PORT_INA219_I2C1:
    case PORT_SHT_I2C0: case PORT_SHT_I2C1:
    case PORT_AHT20_I2C0: case PORT_AHT20_I2C1:
    case PORT_MCP342x_I2C0: case PORT_ADS1115_I2C0:
        return readI2cSensor(reading);
    case PORT_SAT_NUM:
        if (inputs.gnss_enable)
        {
            getSAT(reading);
            return true;
        }
        else
        {
            log_d("Not enable GNSS");
        }
        break;
    case PORT_SAT_HDOP:
        if (inputs.gnss_enable)
        {
            getSAT(reading);
            return true;
        }
        else
        {
            log_d("Not enable GNSS");
        }
        break;
    case PORT_BATTERY:
        return getBAT(reading);
        break;
    case PORT_CPU_TEMP:
        getCPU_TEMP(reading);
        break;
    case PORT_CNT_0:
        return sampleCounter(reading, cnt0);
    case PORT_CNT_1:
        return sampleCounter(reading, cnt1);
    case PORT_LOGIC:
        return getLOGIC(reading);
    case PORT_DS1820:
        if(inputs.onewire_enable){
            getDS1820();
            return true;
        }
        break; 
          
    default:
        log_d("Sensor Not config");
        break;
    }

    return false;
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

InitOutcome fw::sensor::initializeDevice(const SensorInputs &inputs, int row)
{
    if (row < 0 || row >= SENSOR_NUMBER)
        return InitOutcome::Attempted;
    const auto &sensor = inputs.sensor[row];
    switch (sensor.port)
    {
    case PORT_CNT_0:
    case PORT_CNT_1:
        if (!fw::board::availableForDigitalInput(sensor.address))
            return InitOutcome::Failed;
        pinMode(sensor.address, INPUT);
        attachInterrupt(sensor.address, sensor.port == PORT_CNT_0 ? pulse_ch0 : pulse_ch1, RISING);
        break;
    case PORT_BME280_I2C0: case PORT_BME280_I2C1:
    case PORT_BMP280_I2C0: case PORT_BMP280_I2C1:
    case PORT_SI7021_I2C0: case PORT_SI7021_I2C1:
    case PORT_CCS811_I2C0: case PORT_CCS811_I2C1:
    case PORT_INA219_I2C0: case PORT_INA219_I2C1:
    case PORT_SHT_I2C0: case PORT_SHT_I2C1:
    case PORT_AHT20_I2C0: case PORT_AHT20_I2C1:
    case PORT_MCP342x_I2C0: case PORT_ADS1115_I2C0: case PORT_ADS1115_I2C1:
        return initializeI2cSensor(inputs, row);
    }
    return InitOutcome::Attempted;
}

void fw::sensor::setupFixedSensors()
{
    // A concurrent battery read may occupy the owner during wake. Retry
    // once without repeating fixed setup or blocking unrelated devices.
    if (!fw::board::resumeAnalogPins() && !fw::board::resumeAnalogPins())
        log_e("Could not restore all analog inputs");

#if defined(T_BEAM_S3_1W)
    fanInit();
#endif
}
