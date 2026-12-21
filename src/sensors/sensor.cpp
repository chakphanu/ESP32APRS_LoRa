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
#include "sensors/lifecycle.h"
#include "config.h"
#include "config_persistence.h"
#include "inputs.h"
#include "board/i2c.h"
#include "board/power_state.h"
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_Si7021.h>
#include <Adafruit_CCS811.h>
#include <Adafruit_INA219.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_AHTX0.h>
#include <SHTSensor.h>
#include <MCP342x.h>
#include <ModbusMaster.h>
#include "gnss/task.h"
#include <TinyGPS++.h>
#include <soc/gpio_struct.h>
#include <ESPCPUTemp.h>
//#include <OneWire.h>
//#include <DallasTemperature.h>

//#include "DS18B20.h" // Digital Thermometer, 12bit
//#include "OneWireHub.h"

extern ModbusMaster modbus;

// The worker keeps this snapshot across park and worker recreation so that
// unchanged rain accumulators survive both warm and full initialization.
static SensorInputs activeInputs;
static bool inputsReceived = false;

static bool refreshInputs(bool &reset, SensorRowChanges &rowChanges, bool &changed, bool acceptReset = true)
{
    const fw::settings::Read read;
    if (!acceptReset && fw::sensor::resetRequested())
        return false;
    if (!fw::sensor::takeReset(read, reset))
        return false;
    rowChanges = {};
    changed = false;
    if (!read && inputsReceived)
    {
        // No settings mutex was created at boot, so the boot values are
        // immutable. Reuse their snapshot even across worker recreation.
        return true;
    }

    const bool bus0Changed = activeInputs.i2c_enable != config.i2c_enable ||
        activeInputs.i2c_sda_pin != config.i2c_sda_pin || activeInputs.i2c_sck_pin != config.i2c_sck_pin ||
        activeInputs.i2c_freq != config.i2c_freq;
    const bool bus1Changed = activeInputs.i2c1_enable != config.i2c1_enable ||
        activeInputs.i2c1_sda_pin != config.i2c1_sda_pin || activeInputs.i2c1_sck_pin != config.i2c1_sck_pin ||
        activeInputs.i2c1_freq != config.i2c1_freq;
    const bool modbusChanged = activeInputs.modbus_enable != config.modbus_enable ||
        activeInputs.modbus_channel != config.modbus_channel || activeInputs.modbus_de_gpio != config.modbus_de_gpio;
    const bool gnssChanged = activeInputs.gnss_enable != config.gnss_enable;
    const bool onewireChanged = activeInputs.onewire_enable != config.onewire_enable;
    changed = !inputsReceived || bus0Changed || bus1Changed || modbusChanged || gnssChanged || onewireChanged ||
        activeInputs.modbus_address != config.modbus_address;
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        const SensorInfo &next = config.sensor[i];
        SensorInfo &previous = activeInputs.sensor[i];
        const bool rowChanged = !sameSensorIdentity(previous, next);
        const bool transportChanged = (bus0Changed && usesSensorBus0(next.port)) ||
            (bus1Changed && usesSensorBus1(next.port)) || (modbusChanged && usesSensorModbus(next.port)) ||
            (gnssChanged && (next.port == PORT_SAT_NUM || next.port == PORT_SAT_HDOP)) ||
            (onewireChanged && next.port == PORT_DS1820);
        if (inputsReceived && (rowChanged || transportChanged))
        {
            const uint16_t bit = uint16_t(1) << i;
            rowChanges.identity |= bit;
            // Changing the pulse calibration changes future rainfall, while
            // the measured cumulative rainfall is still in the same unit.
            if (!transportChanged && next.type == SENSOR_RAIN &&
                (next.port == PORT_CNT_0 || next.port == PORT_CNT_1) && sameSensorSource(previous, next))
                rowChanges.preserveRain |= bit;
        }
        if (!inputsReceived || rowChanged || !sameSensorTimingAndName(previous, next))
        {
            previous = next;
            changed = true;
        }
    }
    if (changed)
    {
        activeInputs.i2c_enable = config.i2c_enable;
        activeInputs.i2c_sda_pin = config.i2c_sda_pin;
        activeInputs.i2c_sck_pin = config.i2c_sck_pin;
        activeInputs.i2c_freq = config.i2c_freq;
        activeInputs.i2c1_enable = config.i2c1_enable;
        activeInputs.i2c1_sda_pin = config.i2c1_sda_pin;
        activeInputs.i2c1_sck_pin = config.i2c1_sck_pin;
        activeInputs.i2c1_freq = config.i2c1_freq;
        activeInputs.modbus_enable = config.modbus_enable;
        activeInputs.modbus_channel = config.modbus_channel;
        activeInputs.modbus_de_gpio = config.modbus_de_gpio;
        activeInputs.modbus_address = config.modbus_address;
        activeInputs.gnss_enable = config.gnss_enable;
        activeInputs.onewire_enable = config.onewire_enable;
    }
    inputsReceived = true;
    return true;
}

// ModbusMaster invokes both callbacks synchronously from the worker. The pin
// is fixed by bindModbus until the response has been processed.
static int8_t modbusDePin = -1;

static void preTransmission()
{
    pinMode(modbusDePin, OUTPUT);
    digitalWrite(modbusDePin, 1);
}

static void postTransmission()
{
    pinMode(modbusDePin, OUTPUT);
    digitalWrite(modbusDePin, 0);
}

static void bindModbusDe(int8_t pin)
{
    modbusDePin = pin;
    modbus.preTransmission(pin >= 0 ? preTransmission : nullptr);
    modbus.postTransmission(pin >= 0 ? postTransmission : nullptr);
}

void initModbus()
{
    // Boot calls this before the sensor task and settings writers start.
    bool reset = false, changed = false;
    SensorRowChanges rowChanges{};
    if (!refreshInputs(reset, rowChanges, changed))
        return;
    const SensorInputs &inputs = activeInputs;
    log_d("MODBUS config");
    if (inputs.modbus_enable)
    {
        if (inputs.modbus_channel == 1)
            modbus.begin(inputs.modbus_address, Serial0);
        else if (inputs.modbus_channel == 2)
            modbus.begin(inputs.modbus_address, Serial1);
#ifdef __XTENSA__
        else if (inputs.modbus_channel == 3)
            modbus.begin(inputs.modbus_address, Serial2);
#endif
        else
            return;
        bindModbusDe(inputs.modbus_de_gpio);
        if (modbusDePin >= 0)
            pinMode(modbusDePin, OUTPUT);
    }
}

static bool bindModbus(const SensorInputs &inputs, uint8_t slave)
{
    if (inputs.modbus_channel == 1)
        modbus.begin(slave, Serial);
    else if (inputs.modbus_channel == 2)
        modbus.begin(slave, Serial1);
#if !defined(CONFIG_IDF_TARGET_ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32C6)
    else if (inputs.modbus_channel == 3)
        modbus.begin(slave, Serial2);
#endif
    else
        return false;
    bindModbusDe(inputs.modbus_enable ? inputs.modbus_de_gpio : -1);
    return true;
}

static inline bool i2c0_lock()  { return i2c0_mutex && xSemaphoreTake(i2c0_mutex, pdMS_TO_TICKS(500)) == pdTRUE; }
static inline void i2c0_unlock(){ if (i2c0_mutex) xSemaphoreGive(i2c0_mutex); }
static inline bool i2c1_lock()  { return i2c1_mutex && xSemaphoreTake(i2c1_mutex, pdMS_TO_TICKS(500)) == pdTRUE; }
static inline void i2c1_unlock(){ if (i2c1_mutex) xSemaphoreGive(i2c1_mutex); }
extern RTC_DATA_ATTR bool pwr_status;
#ifdef TTGO_T_Beam_S3_SUPREME_V3
#include <XPowersLib.h>
extern XPowersAXP2101 PMU;
#endif

Adafruit_BME280 *bme=NULL;    // I2C
Adafruit_BMP280 *bmp280=NULL; // I2C
Adafruit_Si7021 *Si7021=NULL;
Adafruit_CCS811 *ccs=NULL;
Adafruit_INA219 *ina219=NULL;
SHTSensor *sht=NULL; // Supported sensors:SHTC1, SHTC3, SHTW1, SHTW2, SHT3x-DIS (I2C), SHT2x, SHT85, SHT3x-ARP, SHT4x
MCP342x *mcp342x=NULL; // Supported MCP3421, MCP3422, MCP3424, MCP3425, MCP3426, MCP3427
Adafruit_ADS1115 *ads=NULL;  /* Use this for the 16-bit version */
Adafruit_AHTX0 *aht=NULL;    // I2C
//OneWire *oneWire=NULL;
//DallasTemperature *ds1820;

// OneWireHub *oneWire=NULL;
// //auto hub = OneWireHub(pin_onewire);

// auto ds18b20 = DS18B20(DS18B20::family_code, 0x00, 0x00, 0xB2, 0x18, 0xDA,
//                        0x00); // DS18B20: 9-12bit, -55 -  +85 degC


SensorData sen[SENSOR_NUMBER];

static portMUX_TYPE pulseMux = portMUX_INITIALIZER_UNLOCKED;
static RTC_DATA_ATTR volatile unsigned long cnt0, cnt1;

// Series resistor value
#define SERIESRESISTOR 10000

// Nominal resistance at 25C
#define THERMISTORNOMINAL 10000

// Nominal temperature in degrees
#define TEMPERATURENOMINAL 25

// Beta coefficient
#define BCOEFFICIENT 3950

double getTempNTC(double Vout)
{
    double average, kelvin, resistance, celsius;
    int i;
#if defined(T_BEAM_S3_1W) //R2 to gnd
    resistance = SERIESRESISTOR * (3300 - Vout) / Vout;
#else
    //NTC to gnd
    resistance = SERIESRESISTOR * Vout / (3300 - Vout);
#endif
    //log_d("ADC=%0.fmV R=%0.1f", Vout, resistance);
    // Convert to resistanceresistance = 4095 / average - 1;resistance = SERIESRESISTOR/resistance;
    /*
     * Use Steinhart equation (simplified B parameter equation) to convert resistance to kelvin
     * B param eq: T = 1/( 1/To + 1/B * ln(R/Ro) )
     * T = Temperature in Kelvin
     * R = Resistance measured
     * Ro = Resistance at nominal temperature
     * B = Coefficent of the thermistor
     * To = Nominal temperature in kelvin
     */
    double R1 = 10000.0;  // voltage divider resistor value
#if defined(T_BEAM_S3_1W)
    double Beta = 3380.0; // NCP18XH103F03RB (10k, B25/50 = 3380 K)
#else
    double Beta = 3950.0; // Beta value
#endif
    double To = 298.15;   // Temperature in Kelvin for 25 degree Celsius
    double Ro = 10000.0;  // Resistance of Thermistor at 25 degree Celsius

    double T = 1 / (1 / To + log(resistance / Ro) / Beta); // Temperature in Kelvin
    celsius = T - 273.15F;                                 // Celsius

    // kelvin = resistance / THERMISTORNOMINAL;               // R/Ro
    // kelvin = log(kelvin);                                  // ln(R/Ro)
    // kelvin = (1 / BCOEFFICIENT) * kelvin;                  // 1/B * ln(R/Ro)
    // kelvin = (1 / (TEMPERATURENOMINAL + 273.15)) + kelvin; // 1/To + 1/B * ln(R/Ro)
    // kelvin = 1 / kelvin;                                   // 1/( 1/To + 1/B * ln(R/Ro) )​

    // // Convert Kelvin to Celsius
    // celsius = kelvin - 273.15;

    // Send the value back to be displayed
    return celsius;
}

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
#define FAN_NTC_PIN 14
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

    const float mv = (float)analogReadMilliVolts(FAN_NTC_PIN);
    /* An open (3V3) or shorted (0V) probe would read like an extreme
       temperature - keep the fan off instead of running it flat out. */
    if (mv < 50.0F || mv > 3250.0F)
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
    pinMode(FAN_NTC_PIN, INPUT);
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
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

static void dispSensor(const SensorInputs &inputs)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (inputs.sensor[i].enable && sen[i].visable)
        {
            log_d("SENSOR#%d %s: %.1f %s\tAvg: %.1f %s", i+1, inputs.sensor[i].parm, sen[i].sample, inputs.sensor[i].unit, sen[i].average, inputs.sensor[i].unit);
            // switch (inputs.sensor[i].type)
            // {
            // case SENSOR_TEMPERATURE:
            //     log_d("Temperature: %.1f \tAvg: %.1f C", sen[i].sample, sen[i].average);
            //     break;
            // case SENSOR_HUMIDITY:
            //     log_d("Humidity: %.1f \tAvg: %.1f %%RH", sen[i].sample, sen[i].average);
            //     break;
            // case SENSOR_PM25:
            //     log_d("PM2.5: %d \tAvg: %.1f μg/m³", (int)sen[i].sample, sen[i].average);
            //     break;
            // case SENSOR_PM100:
            //     log_d("PM10: %d \tAvg: %.1fd μg/m³", (int)sen[i].sample, sen[i].average);
            //     break;
            // case SENSOR_CO2:
            //     log_d("Co2: %d \tAvg: %.1f ppm", (int)sen[i].sample, sen[i].average);
            //     break;
            // case SENSOR_CH2O:
            //     log_d("CH2O: %d \tAvg: %.1fd μg/m³", (int)sen[i].sample, sen[i].average);
            //     break;
            // case SENSOR_TVOC:
            //     log_d("TVOC: %d \tAvg: %.1fd μg/m³", (int)sen[i].sample, sen[i].average);
            //     break;
            // default:
            //     break;
            // }
        }
    }
}

static bool sensorUpdateSum(const SensorInputs &inputs, int i, double val)
{
    double sample;
    if (i >= SENSOR_NUMBER)
        return false;
    sen[i].visable = true;
    sample = (inputs.sensor[i].eqns[0] * pow(val, 2)) + (inputs.sensor[i].eqns[1] * val) + inputs.sensor[i].eqns[2];
    sen[i].sample += sample;
    sen[i].sum += sample;
    sen[i].counter++;
    sen[i].timeSample = millis();
    sen[i].timeTick = millis() + ((unsigned long)inputs.sensor[i].samplerate * 1000);
    if ((millis() - sen[i].timeAvg) > (inputs.sensor[i].averagerate * 1000))
    {
        if (sen[i].counter > 0)
            sen[i].average += sen[i].sum / sen[i].counter;
        else
            sen[i].average += sen[i].sum;
        sen[i].sum = 0;
        sen[i].counter = 0;
        sen[i].timeAvg = millis();
    }
    return true;
}

static bool sensorUpdate(const SensorInputs &inputs, int i, double val)
{
    if (i >= SENSOR_NUMBER)
        return false;
    sen[i].visable = true;
    sen[i].sample = val;
    sen[i].sample = (inputs.sensor[i].eqns[0] * pow(sen[i].sample, 2)) + (inputs.sensor[i].eqns[1] * sen[i].sample) + inputs.sensor[i].eqns[2];
    sen[i].sum += sen[i].sample;
    sen[i].counter++;
    sen[i].timeSample = millis();
    sen[i].timeTick = millis() + ((unsigned long)inputs.sensor[i].samplerate * 1000);
    if ((millis() - sen[i].timeAvg) > (inputs.sensor[i].averagerate * 1000))
    {
        if (sen[i].counter > 0)
            sen[i].average = sen[i].sum / sen[i].counter;
        else
            sen[i].average = sen[i].sum;
        sen[i].sum = 0;
        sen[i].counter = 0;
        sen[i].timeAvg = millis();
    }
    return true;
}

static bool getCPU_TEMP(const SensorInputs &inputs, uint8_t port)
{
    ESPCPUTemp tempSensor;

    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (inputs.sensor[i].type == SENSOR_TEMPERATURE)
        {
            if(!inputs.sensor[i].enable) continue;
            if (inputs.sensor[i].port == port){
                if (tempSensor.begin())
                {
                    float temperature = tempSensor.getTemp();
                    sensorUpdate(inputs, i, (double)temperature);
                }
                else
                {
                    log_d("CPU Temp Sensor not available");
                    return false;
                }
            }
        }       
    }
    return true;
}
static bool getBAT(const SensorInputs &inputs, uint8_t port)
{
    // analogReadResolution(12);
    // analogSetAttenuation(ADC_11db);
    // double val=(double)analogReadMilliVolts(port);
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (inputs.sensor[i].type == SENSOR_BAT_VOLTAGE)
        {
            if (inputs.sensor[i].port == port){
#ifdef TTGO_T_Beam_S3_SUPREME_V3
            VBat = (double)PMU.getBattVoltage() / 1000;
            sensorUpdate(inputs, i, VBat);
#elif defined(HELTEC_HTIT_TRACKER)
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            digitalWrite(2, HIGH);
            delay(10);
            VBat = (double)analogReadMilliVolts(1) / 204.08F;  //390k/100k Voltage divider
            sensorUpdate(inputs, i, VBat + 0.285F); //Add offset 0.285V
            digitalWrite(2, LOW);
#elif defined(HELTEC_V3_GPS)
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            digitalWrite(37, HIGH);
            delay(10);
            VBat = (double)analogReadMilliVolts(1) / 204.08F;  //390k/100k Voltage divider
            sensorUpdate(inputs, i, VBat + 0.285F); //Add offset 0.285V
            digitalWrite(37, LOW);
#elif defined(APRS_LORA_HT)
            VBat = (double)analogReadMilliVolts(3) / 595.24F;
            sensorUpdate(inputs, i, VBat);
#elif defined(T_BEAM_S3_1W)
            // if(!VBat_Flag){
            //     analogReadResolution(12);
            //     analogSetAttenuation(ADC_11db);
            //     VBat = (double)analogReadMilliVolts(4) / 333.289F;    
            // }
            sensorUpdate(inputs, i, VBat);
#elif defined(BUOY)
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            VBat = (double)analogReadMilliVolts(0) / 595.24F;
            sensorUpdate(inputs, i, VBat);
#endif
            }
        }
        else if (inputs.sensor[i].type == SENSOR_BAT_PERCENT)
        {
#ifdef TTGO_T_Beam_S3_SUPREME_V3
            sensorUpdate(inputs, i, (double)PMU.getBatteryPercent());
#endif
        }
    }
    return true;
}

static bool getLOGIC(const SensorInputs &inputs, uint8_t port)
{

    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if(!inputs.sensor[i].enable) continue;
        if (inputs.sensor[i].port == port)
        {
            double val=0;
            if(digitalRead((uint8_t)inputs.sensor[i].address)) val=1;
            sensorUpdate(inputs, i, (double)val);
            break;
        }
    }
    return true;
}

static bool getDS1820(const SensorInputs &inputs, uint8_t port)
{    
    // oneWire->attach(ds18b20);
    // //if(ds1820==NULL) return false;
    // //ds1820->requestTemperatures();
    // ds18b20.setTemperature(int8_t(85));
    // for (int i = 0; i < SENSOR_NUMBER; i++)
    // {
    //     if(!inputs.sensor[i].enable) continue;
    //     if (inputs.sensor[i].port == port)
    //     {
    //         float val=0;
    //         //val=ds1820->getTempCByIndex(inputs.sensor[i].address);
    //         val=ds18b20.getTemperature();
    //         sensorUpdate(inputs, i, (double)val);
    //         break;
    //     }
    // }
    return true;
}

static void sampleCounter(const SensorInputs &inputs, uint8_t port, volatile unsigned long &counter)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (!inputs.sensor[i].enable || inputs.sensor[i].port != port)
            continue;

        // Pulses arriving during calibration belong to the next sample.
        portENTER_CRITICAL(&pulseMux);
        const unsigned long pulses = counter;
        counter = 0;
        portEXIT_CRITICAL(&pulseMux);

        if (inputs.sensor[i].type == SENSOR_RAIN)
            sensorUpdateSum(inputs, i, pulses);
        else
            sensorUpdate(inputs, i, pulses);
        break;
    }
}

static bool getADC(const SensorInputs &inputs, uint8_t pin)
{
    double val = 0;
    //set the resolution to 12 bits (0-4095)
    analogReadResolution(12);
    // Optional: Set different attenaution (default is ADC_11db)
    analogSetAttenuation(ADC_11db);
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if(!inputs.sensor[i].enable) continue;
        if (((inputs.sensor[i].type == SENSOR_VOLTAGE)||(inputs.sensor[i].type == SENSOR_BAT_VOLTAGE)) && (inputs.sensor[i].port == PORT_ADC))
        {
            val = (double)analogReadMilliVolts(inputs.sensor[i].address);
            sensorUpdate(inputs, i, (double)val); // mV /595.24F; 4.2V=>> *0.0016799946
        }
        else if (inputs.sensor[i].type == SENSOR_CURRENT && inputs.sensor[i].port == PORT_ADC)
        {
            val = (double)analogReadMilliVolts(inputs.sensor[i].address);
            sensorUpdate(inputs, i, (double)val); // mA
        }
        else if (inputs.sensor[i].type == SENSOR_POWER && inputs.sensor[i].port == PORT_ADC)
        {
            val = (double)analogReadMilliVolts(inputs.sensor[i].address);
            sensorUpdate(inputs, i, (double)val); // mW
        }
        else if (((inputs.sensor[i].type == SENSOR_TEMPERATURE)||(inputs.sensor[i].type == SENSOR_WATER_TEMPERATURE)) && (inputs.sensor[i].port == PORT_ADC))
        {
            val = (double)analogReadMilliVolts(inputs.sensor[i].address);
            TempNTC = (double)getTempNTC(val);
            sensorUpdate(inputs, i, TempNTC); // NTC 10K
        }
    }
    return true;
}

static bool getBME_I2C(const SensorInputs &inputs, Adafruit_BME280 &node, uint8_t port)
{
    bool result;
    node.setSampling(Adafruit_BME280::MODE_FORCED,
                     Adafruit_BME280::SAMPLING_X2, // temperature
                     Adafruit_BME280::SAMPLING_X4, // pressure
                     Adafruit_BME280::SAMPLING_X2, // humidity
                     Adafruit_BME280::FILTER_X16);
    result = node.takeForcedMeasurement(); // has no effect in normal mode
    if (result)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if(!inputs.sensor[i].enable) continue;
            if (inputs.sensor[i].type == SENSOR_TEMPERATURE && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, node.readTemperature()); // Temperature
            }
            else if (inputs.sensor[i].type == SENSOR_HUMIDITY && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, node.readHumidity()); // Humidity
            }
            else if (inputs.sensor[i].type == SENSOR_PRESSURE && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, node.readPressure() / 100.0F); // Pressure
            }
            // else if (inputs.sensor[i].type == SENSOR_ALTITUDE && inputs.sensor[i].port == port)
            // {
            //     sensorUpdate(inputs, i, node.readAltitude(1013.25)); // Altutude
            // }
        }
        return true;
    }
    return false;
}
// bool getBME_I2C1(Adafruit_BME280 &node)
// {
//     bool result;
//     node.setSampling(Adafruit_BME280::MODE_FORCED,
//                      Adafruit_BME280::SAMPLING_X1, // temperature
//                      Adafruit_BME280::SAMPLING_X1, // pressure
//                      Adafruit_BME280::SAMPLING_X1, // humidity
//                      Adafruit_BME280::FILTER_OFF);
//     result = node.takeForcedMeasurement(); // has no effect in normal mode
//     if (result)
//     {
//         for (int i = 0; i < SENSOR_NUMBER; i++)
//         {
//             if (inputs.sensor[i].type == SENSOR_TEMPERATURE && inputs.sensor[i].port == PORT_BME280_I2C1)
//             {
//                 sensorUpdate(inputs, i, node.readTemperature()); // Temperature
//             }
//             else if (inputs.sensor[i].type == SENSOR_HUMIDITY && inputs.sensor[i].port == PORT_BME280_I2C1)
//             {
//                 sensorUpdate(inputs, i, node.readHumidity()); // Humidity
//             }
//             else if (inputs.sensor[i].type == SENSOR_PRESSURE && inputs.sensor[i].port == PORT_BME280_I2C1)
//             {
//                 sensorUpdate(inputs, i, node.readPressure() / 100.0F); // Pressure
//             }
//         }
//         return true;
//     }
//     return false;
// }

static bool getBMP_I2C(const SensorInputs &inputs, Adafruit_BMP280 &node, uint8_t port)
{
    bool dataUpdated = false;

    // ✅ Check sensor ID to verify BMP280 is connected
    // uint8_t sensorID = node.sensorID();
    // if (sensorID == 0 || sensorID == 0xFF) {
    //     log_e("BMP280: Invalid sensor ID 0x%02X - sensor not connected!", sensorID);
    //     return false;
    // }

    /* Default settings from datasheet. */
    node.setSampling(Adafruit_BMP280::MODE_FORCED,
                     Adafruit_BMP280::SAMPLING_X16,
                     Adafruit_BMP280::SAMPLING_X16,
                     Adafruit_BMP280::FILTER_OFF,
                     Adafruit_BMP280::STANDBY_MS_1);

    if (!node.takeForcedMeasurement()) {
        log_e("BMP280: Failed to take forced measurement");
        return false;
    }

    float pressure = node.readPressure();
    float temperature = node.readTemperature();

    // ✅ Validate readings
    if (isnan(pressure) || isnan(temperature)) {
        log_e("BMP280: Invalid readings - Pressure: %.2f, Temperature: %.2f", pressure, temperature);
        return false;
    }

    // ✅ Check for reasonable value ranges
    if (temperature < -40 || temperature > 85) {
        log_e("BMP280: Temperature out of range: %.2f°C (valid: -40 to +85°C)", temperature);
        return false;
    }

    if (pressure < 30000 || pressure > 110000) {
        log_e("BMP280: Pressure out of range: %.2f Pa (valid: 30000 to 110000 Pa)", pressure);
        return false;
    }

    // ✅ Update all enabled sensors for this port
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if(!inputs.sensor[i].enable) continue;

        if (inputs.sensor[i].type == SENSOR_TEMPERATURE && inputs.sensor[i].port == port)
        {
            sensorUpdate(inputs, i, temperature);
            dataUpdated = true;
            log_d("BMP280: Temperature = %.2f°C", temperature);
        }
        else if (inputs.sensor[i].type == SENSOR_PRESSURE && inputs.sensor[i].port == port)
        {
            sensorUpdate(inputs, i, pressure / 100.0F);
            dataUpdated = true;
            log_d("BMP280: Pressure = %.2f hPa", pressure / 100.0F);
        }
    }

    return dataUpdated;
}

static bool getSI7021_I2C(const SensorInputs &inputs, Adafruit_Si7021 &node, uint8_t port)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if(!inputs.sensor[i].enable) continue;
        if (inputs.sensor[i].type == SENSOR_TEMPERATURE && inputs.sensor[i].port == port)
        {
            sensorUpdate(inputs, i, node.readTemperature()); // Temperature
        }
        else if (inputs.sensor[i].type == SENSOR_HUMIDITY && inputs.sensor[i].port == port)
        {
            sensorUpdate(inputs, i, node.readHumidity()); // Humidity
        }
    }
    return true;
}

static bool getSHT_I2C(const SensorInputs &inputs, SHTSensor &node, uint8_t port)
{
    node.setAccuracy(SHTSensor::SHT_ACCURACY_MEDIUM); // only supported by SHT3x
    if (node.readSample())
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if(!inputs.sensor[i].enable) continue;
            if (inputs.sensor[i].type == SENSOR_TEMPERATURE && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, node.getTemperature()); // Temperature
            }
            else if (inputs.sensor[i].type == SENSOR_HUMIDITY && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, node.getHumidity()); // Humidity
            }
        }
        return true;
    }
    return false;
}

static bool getAHT20_I2C(const SensorInputs &inputs, Adafruit_AHTX0 &node, uint8_t port)
{
     sensors_event_t humidity, temp;
     node.getEvent(&humidity, &temp);// populate temp and humidity objects with fresh data
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if(!inputs.sensor[i].enable) continue;
        if (inputs.sensor[i].type == SENSOR_TEMPERATURE && inputs.sensor[i].port == port)
        {
            sensorUpdate(inputs, i, temp.temperature); // Temperature
        }
        else if (inputs.sensor[i].type == SENSOR_HUMIDITY && inputs.sensor[i].port == port)
        {
            sensorUpdate(inputs, i, humidity.relative_humidity); // Humidity
        }
    }
    return true;
}

static bool getMCP342x_I2C(const SensorInputs &inputs, MCP342x &node, int idx)
{
    uint8_t port = inputs.sensor[idx].address;
    long value = 0;
    MCP342x::Channel channel = MCP342x::channel1;
    MCP342x::Config status;
    if(port == 0){
        channel = MCP342x::channel1; // Channel 1
    }
    else if(port == 1){
        channel = MCP342x::channel2; // Channel 2
    }
    else if(port == 2){
        channel = MCP342x::channel3; // Channel 3
    }
    else if(port == 3){
        channel = MCP342x::channel4; // Channel 4
    }
    else{
        log_e("MCP342x Invalid idx %d ,port %d",idx, port);
        return false;   
    }
    uint8_t err = node.convertAndRead(channel, MCP342x::oneShot,
        MCP342x::resolution18, MCP342x::gain1,
        1000000, value, status);
    //log_d("MCP342x idx: %i port: %i value: %d",idx,port, value);
    if (!err)
    {
        if(!inputs.sensor[idx].enable) return false;
        sensorUpdate(inputs, idx, (double)value); //update sensor value
        return true;
    }
    return false;
}

static bool getADS1115_I2C(const SensorInputs &inputs, Adafruit_ADS1115 &node, int idx)
{
    int16_t adc=0;
    uint8_t port = inputs.sensor[idx].address;
    long value = 0;
    adc = node.readADC_SingleEnded(port);
    if(adc>0){
        if (inputs.sensor[idx].type == SENSOR_VOLTAGE)
        {
            sensorUpdate(inputs, idx, node.computeVolts(adc)); // Voltage
        }else{
            sensorUpdate(inputs, idx, (double)adc); //update sensor value
        }
        return true;
    }

    return false;
}

static bool getCCS_I2C(const SensorInputs &inputs, Adafruit_CCS811 &node, uint8_t port)
{
    if (!node.readData())
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if(!inputs.sensor[i].enable) continue;
            if (inputs.sensor[i].type == SENSOR_CO2 && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, (double)node.geteCO2()); // Co2
                log_d("CCS811 Co2 %d PPM",node.geteCO2());
            }
            else if (inputs.sensor[i].type == SENSOR_TVOC && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, (double)node.getTVOC()); // TVOC
            }
        }
        return true;
    }
    return false;
}

static bool getINA219_I2C(const SensorInputs &inputs, Adafruit_INA219 &node, uint8_t port)
{
    if (node.success())
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if(!inputs.sensor[i].enable) continue;
            if (inputs.sensor[i].type == SENSOR_VOLTAGE && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, node.getBusVoltage_V()); // Voltage
            }
            else if (inputs.sensor[i].type == SENSOR_CURRENT && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, node.getCurrent_mA()); // Current
            }
            else if (inputs.sensor[i].type == SENSOR_POWER && inputs.sensor[i].port == port)
            {
                sensorUpdate(inputs, i, node.getPower_mW()); // Power
            }
        }
        return true;
    }
    return false;
}

static bool getSAT(const SensorInputs &inputs)
{
    if (inputs.gnss_enable)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if(!inputs.sensor[i].enable) continue;
            if (inputs.sensor[i].type == SENSOR_SAT_NUM)
            {
                sensorUpdate(inputs, i, (double)gps.satellites.value()); // gps num
            }
            else if (inputs.sensor[i].type == SENSOR_SAT_HDOP)
            {
                sensorUpdate(inputs, i, (double)gps.hdop.hdop()); // HDOP
            }
        }
        return true;
    }
    return false;
}

static bool getM701Modbus(const SensorInputs &inputs, ModbusMaster &node)
{
    uint8_t result;

    result = node.readHoldingRegisters(0x0002, 7);
    if (result == node.ku8MBSuccess)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if(!inputs.sensor[i].enable) continue;
            if (inputs.sensor[i].type == SENSOR_CO2 && inputs.sensor[i].port == PORT_M701)
            {
                sensorUpdate(inputs, i, node.getResponseBuffer(0)); // Co2
            }
            else if (inputs.sensor[i].type == SENSOR_CH2O && inputs.sensor[i].port == PORT_M701)
            {
                sensorUpdate(inputs, i, node.getResponseBuffer(1)); // CH2O
            }
            else if (inputs.sensor[i].type == SENSOR_TVOC && inputs.sensor[i].port == PORT_M701)
            {
                sensorUpdate(inputs, i, node.getResponseBuffer(2)); // TVOC
            }
            else if (inputs.sensor[i].type == SENSOR_PM25 && inputs.sensor[i].port == PORT_M701)
            {
                sensorUpdate(inputs, i, node.getResponseBuffer(3)); // PM 2.5
            }
            else if (inputs.sensor[i].type == SENSOR_PM100 && inputs.sensor[i].port == PORT_M701)
            {
                sensorUpdate(inputs, i, node.getResponseBuffer(4)); // PM 10.0
            }
            else if (inputs.sensor[i].type == SENSOR_TEMPERATURE && inputs.sensor[i].port == PORT_M701)
            {
                sensorUpdate(inputs, i, node.getResponseBuffer(5)); // Temperature
            }
            else if (inputs.sensor[i].type == SENSOR_HUMIDITY && inputs.sensor[i].port == PORT_M701)
            {
                sensorUpdate(inputs, i, node.getResponseBuffer(6)); // Humidity
            }
        }
        // co2 = (uint32_t)node.getResponseBuffer(0);                        // Co2 PPM
        // ch2o = node.getResponseBuffer(1);                       // ug
        // tvoc = node.getResponseBuffer(2);                       // ug
        // pm25 = node.getResponseBuffer(3);                       // PM2.5ug
        // pm100 = node.getResponseBuffer(4);                      // PM10 ug
        // &temperature = (double)node.getResponseBuffer(5) / 10.0f; // C
        // humidity = (double)node.getResponseBuffer(6) / 10.0f;    //%RH
        return true;
    }
    else
    {
        // for (int i = 0; i < SENSOR_NUMBER; i++)
        // {
        //     if(inputs.sensor[i].type == SENSOR_CO2 | )
        //     sen[i].visable = false;
        // }
    }
    return false;
}

static bool getM702Modbus(const SensorInputs &inputs, ModbusMaster &node)
{
    uint8_t result;

    result = node.readHoldingRegisters(0x0006, 5);
    if (result == node.ku8MBSuccess)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if(!inputs.sensor[i].enable) continue;
            if (inputs.sensor[i].type == SENSOR_TVOC && inputs.sensor[i].port == PORT_M702)
            {
                sen[i].visable = true;
                sen[i].sample = (double)node.getResponseBuffer(0); // ug
                sen[i].sample = (inputs.sensor[i].eqns[0] * pow(sen[i].sample, 2)) + (inputs.sensor[i].eqns[1] * sen[i].sample) + inputs.sensor[i].eqns[2];
                sen[i].sum += sen[i].sample;
                sen[i].counter++;
                sen[i].timeSample = millis();
                sen[i].timeTick = millis() + ((unsigned long)inputs.sensor[i].samplerate * 1000);
                if ((millis() - sen[i].timeAvg) > ((unsigned long)inputs.sensor[i].averagerate * 1000))
                {
                    if (sen[i].counter > 0)
                        sen[i].average = sen[i].sum / sen[i].counter;
                    else
                        sen[i].average = sen[i].sum;
                    sen[i].sum = 0;
                    sen[i].counter = 0;
                    sen[i].timeAvg = millis();
                }
            }
            else if (inputs.sensor[i].type == SENSOR_PM25 && inputs.sensor[i].port == PORT_M702)
            {
                sen[i].visable = true;
                sen[i].sample = (double)node.getResponseBuffer(1); // PM2.5ug
                sen[i].sample = (inputs.sensor[i].eqns[0] * pow(sen[i].sample, 2)) + (inputs.sensor[i].eqns[1] * sen[i].sample) + inputs.sensor[i].eqns[2];
                sen[i].sum += sen[i].sample;
                sen[i].counter++;
                sen[i].timeSample = millis();
                sen[i].timeTick = millis() + ((unsigned long)inputs.sensor[i].samplerate * 1000);
                if ((millis() - sen[i].timeAvg) > ((unsigned long)inputs.sensor[i].averagerate * 1000))
                {
                    if (sen[i].counter > 0)
                        sen[i].average = sen[i].sum / sen[i].counter;
                    else
                        sen[i].average = sen[i].sum;
                    sen[i].sum = 0;
                    sen[i].counter = 0;
                    sen[i].timeAvg = millis();
                }
            }
            else if (inputs.sensor[i].type == SENSOR_PM100 && inputs.sensor[i].port == PORT_M702)
            {
                sen[i].visable = true;
                sen[i].sample = (double)node.getResponseBuffer(2); // PM10 ug
                sen[i].sample = (inputs.sensor[i].eqns[0] * pow(sen[i].sample, 2)) + (inputs.sensor[i].eqns[1] * sen[i].sample) + inputs.sensor[i].eqns[2];
                sen[i].sum += sen[i].sample;
                sen[i].counter++;
                sen[i].timeSample = millis();
                sen[i].timeTick = millis() + ((unsigned long)inputs.sensor[i].samplerate * 1000);
                if ((millis() - sen[i].timeAvg) > ((unsigned long)inputs.sensor[i].averagerate * 1000))
                {
                    if (sen[i].counter > 0)
                        sen[i].average = sen[i].sum / sen[i].counter;
                    else
                        sen[i].average = sen[i].sum;
                    sen[i].sum = 0;
                    sen[i].counter = 0;
                    sen[i].timeAvg = millis();
                }
            }
            else if (inputs.sensor[i].type == SENSOR_TEMPERATURE && inputs.sensor[i].port == PORT_M702)
            {
                sen[i].visable = true;
                sen[i].sample = (double)node.getResponseBuffer(3) / 10.0f; // C
                sen[i].sample = (inputs.sensor[i].eqns[0] * pow(sen[i].sample, 2)) + (inputs.sensor[i].eqns[1] * sen[i].sample) + inputs.sensor[i].eqns[2];
                sen[i].sum += sen[i].sample;
                sen[i].counter++;
                sen[i].timeSample = millis();
                sen[i].timeTick = millis() + ((unsigned long)inputs.sensor[i].samplerate * 1000);
                if ((millis() - sen[i].timeAvg) > ((unsigned long)inputs.sensor[i].averagerate * 1000))
                {
                    if (sen[i].counter > 0)
                        sen[i].average = sen[i].sum / sen[i].counter;
                    else
                        sen[i].average = sen[i].sum;
                    sen[i].sum = 0;
                    sen[i].counter = 0;
                    sen[i].timeAvg = millis();
                }
            }
            else if (inputs.sensor[i].type == SENSOR_HUMIDITY && inputs.sensor[i].port == PORT_M702)
            {
                sen[i].visable = true;
                sen[i].sample = (double)node.getResponseBuffer(4) / 10.0f; //%RH
                sen[i].sample = (inputs.sensor[i].eqns[0] * pow(sen[i].sample, 2)) + (inputs.sensor[i].eqns[1] * sen[i].sample) + inputs.sensor[i].eqns[2];
                sen[i].sum += sen[i].sample;
                sen[i].counter++;
                sen[i].timeSample = millis();
                sen[i].timeTick = millis() + ((unsigned long)inputs.sensor[i].samplerate * 1000);
                if ((millis() - sen[i].timeAvg) > ((unsigned long)inputs.sensor[i].averagerate * 1000))
                {
                    if (sen[i].counter > 0)
                        sen[i].average = sen[i].sum / sen[i].counter;
                    else
                        sen[i].average = sen[i].sum;
                    sen[i].sum = 0;
                    sen[i].counter = 0;
                    sen[i].timeAvg = millis();
                }
            }
        }
        // tvoc = node.getResponseBuffer(2);                       // ug
        // pm25 = node.getResponseBuffer(3);                       // PM2.5ug
        // pm100 = node.getResponseBuffer(4);                      // PM10 ug
        // &temperature = (double)node.getResponseBuffer(5) / 10.0f; // C
        // humidity = (double)node.getResponseBuffer(6) / 10.0f;    //%RH
        return true;
    }
    return false;
}

static bool getPZEMModbus(const SensorInputs &inputs, ModbusMaster &node)
{
    uint8_t result;

    result = node.readHoldingRegisters(0x0000, 9);
    if (result == node.ku8MBSuccess)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if(!inputs.sensor[i].enable) continue;
            if (inputs.sensor[i].type == SENSOR_VOLTAGE && inputs.sensor[i].port == PORT_PZEM)
            {
                double val = (double)node.getResponseBuffer(0); // Voltage 0x0000
                val *= 0.1F; //to value 0.1V
                sensorUpdate(inputs, i, val);
            }
            else if (inputs.sensor[i].type == SENSOR_CURRENT && inputs.sensor[i].port == PORT_PZEM)
            {
                uint32_t val32 = (uint32_t)node.getResponseBuffer(2); // Current 0x0002 MSB
                val32 <<= 16;
                val32 |= (uint32_t)node.getResponseBuffer(1); // Current 0x000 LSB
                double val = (double)val32*0.001F; //to value 0.001A
                sensorUpdate(inputs, i, val);
            }
            else if (inputs.sensor[i].type == SENSOR_POWER && inputs.sensor[i].port == PORT_PZEM)
            {
                uint32_t val32 = (uint32_t)node.getResponseBuffer(4); // Power 0x0004 MSB
                val32 <<= 16;
                val32 |= (uint32_t)node.getResponseBuffer(3); // Power 0x0003 LSB
                double val = (double)val32*0.1F; //to value 0.1W
                sensorUpdate(inputs, i, val);
            }
            else if (inputs.sensor[i].type == SENSOR_ENERGY && inputs.sensor[i].port == PORT_PZEM)
            {
                uint32_t val32 = (uint32_t)node.getResponseBuffer(6); // Energy 0x0006 MSB
                val32 <<= 16;
                val32 |= (uint32_t)node.getResponseBuffer(5); // Energy 0x0005 LSB
                double val = (double)val32; //to value 1W
                sensorUpdate(inputs, i, val);
            }
            else if (inputs.sensor[i].type == SENSOR_FREQ && inputs.sensor[i].port == PORT_PZEM)
            {
                double val = (double)node.getResponseBuffer(7); // Frequency 0x0007
                val *= 0.1F; //to value 0.1Hz
                sensorUpdate(inputs, i, val);
            }
            else if (inputs.sensor[i].type == SENSOR_PF && inputs.sensor[i].port == PORT_PZEM)
            {
                double val = (double)node.getResponseBuffer(8); // Frequency 0x0008
                val *= 0.01F; //to value 0.01
                sensorUpdate(inputs, i, val);
            }            
        }
        return true;
    }
    return false;
}

static bool getModbus16Bit(const SensorInputs &inputs, ModbusMaster &node, int i)
{
    uint8_t result;
    uint16_t addr = inputs.sensor[i].address % 1000;
log_d("Modbus Reg=%d",addr);
    result = node.readHoldingRegisters(addr, 1);
    if (result == node.ku8MBSuccess)
    {
        if (inputs.sensor[i].port == PORT_MODBUS_16)
        {
            double val = (double)node.getResponseBuffer(0); // 0x0000
            sensorUpdate(inputs, i, val);
            return true;
        }
    }
    return false;
}

static bool getModbus32Bit(const SensorInputs &inputs, ModbusMaster &node, int i)
{
    uint8_t result;
    uint16_t addr = inputs.sensor[i].address % 1000;

    result = node.readHoldingRegisters(addr, 2);
    if (result == node.ku8MBSuccess)
    {
        if (inputs.sensor[i].port == PORT_MODBUS_32)
        {
            uint32_t val32 = (uint32_t)node.getResponseBuffer(0); // MSB
            val32 <<= 16;
            val32 |= (uint32_t)node.getResponseBuffer(1); // LSB
            double val = (double)val32;                   // to value double
            sensorUpdate(inputs, i, val);
            return true;
        }
    }
    return false;
}

static bool getSensor(const SensorInputs &inputs, int cfgIdx)
{
    bool status;
    // log_d("Sensor Port %d", inputs.sensor[cfgIdx].port);
    uint8_t port = inputs.sensor[cfgIdx].port;
    switch (port)
    {
    case PORT_ADC:
        if(getADC(inputs, inputs.sensor[cfgIdx].address)){
            return true;
        }
        break;
    case PORT_M701:
        if (!bindModbus(inputs, inputs.sensor[cfgIdx].address))
            return false;
        if (getM701Modbus(inputs, modbus))
            return true;
        break;
    case PORT_M702:
        if (!bindModbus(inputs, inputs.sensor[cfgIdx].address))
            return false;
        if (getM702Modbus(inputs, modbus))
            return true;
        break;
    case PORT_PZEM:
        if (!bindModbus(inputs, inputs.sensor[cfgIdx].address))
            return false;
        if (getPZEMModbus(inputs, modbus))
            return true;
        break;
    case PORT_MODBUS_16:
        if (!bindModbus(inputs, inputs.sensor[cfgIdx].address/1000))
            return false;
        if (getModbus16Bit(inputs, modbus,cfgIdx))
            return true;
        break;
    case PORT_MODBUS_32:
        if (!bindModbus(inputs, inputs.sensor[cfgIdx].address/1000))
            return false;
        if (getModbus32Bit(inputs, modbus,cfgIdx))
            return true;
        break;
    case PORT_BME280_I2C0:
        if (inputs.i2c_enable && i2c0_lock())
        {
            bool r = bme != NULL && getBME_I2C(inputs, *bme, PORT_BME280_I2C0);
            i2c0_unlock();
            if (r) return true;
        }
        break;
    case PORT_BME280_I2C1:
        if (inputs.i2c1_enable && i2c1_lock())
        {
            bool r = bme != NULL && getBME_I2C(inputs, *bme, PORT_BME280_I2C1);
            i2c1_unlock();
            if (r) return true;
        }
        break;
    case PORT_BMP280_I2C0:
        if (inputs.i2c_enable && i2c0_lock())
        {
            bool r = bmp280 != NULL && getBMP_I2C(inputs, *bmp280, port);
            i2c0_unlock();
            if (r) return true;
        }
        break;
    case PORT_BMP280_I2C1:
        if (inputs.i2c1_enable && i2c1_lock())
        {
            bool r = bmp280 != NULL && getBMP_I2C(inputs, *bmp280, port);
            i2c1_unlock();
            if (r) return true;
        }
        break;
    case PORT_SI7021_I2C0:
        if (inputs.i2c_enable && i2c0_lock())
        {
            bool r = Si7021 != NULL && getSI7021_I2C(inputs, *Si7021, port);
            i2c0_unlock();
            if (r) return true;
        }
        break;
    case PORT_SI7021_I2C1:
        if (inputs.i2c1_enable && i2c1_lock())
        {
            bool r = Si7021 != NULL && getSI7021_I2C(inputs, *Si7021, port);
            i2c1_unlock();
            if (r) return true;
        }
        break;
    case PORT_CCS811_I2C0:
        if (inputs.i2c_enable && ccs != NULL && i2c0_lock())
        {
            bool r = false;
            if (ccs->available())
            {
                r = getCCS_I2C(inputs, *ccs, port);
            }
            else if (ccs->checkError())
            {
                ccs->begin(inputs.sensor[cfgIdx].address, &Wire);
                log_d("CCS811 Restart boot");
            }
            i2c0_unlock();
            if (r) return true;
        }
        break;
    case PORT_CCS811_I2C1:
        if (inputs.i2c1_enable && ccs != NULL && i2c1_lock())
        {
            bool r = ccs->available() && getCCS_I2C(inputs, *ccs, port);
            i2c1_unlock();
            if (r) return true;
        }
        break;
        case PORT_INA219_I2C0:
        if (inputs.i2c_enable && ina219 != NULL && i2c0_lock())
        {
            bool r = false;
            if (ina219->success())
                r = getINA219_I2C(inputs, *ina219, port);
            else
            {
                ina219->begin(&Wire);
                log_d("INA219 Restart boot");
            }
            i2c0_unlock();
            if (r) return true;
        }
        break;
        #if SOC_I2C_NUM > 1
        case PORT_INA219_I2C1:
        if (inputs.i2c1_enable && ina219 != NULL && i2c1_lock())
        {
            bool r = false;
            if (ina219->success())
                r = getINA219_I2C(inputs, *ina219, port);
            else
            {
                ina219->begin(&Wire1);
                log_d("INA219 Restart boot");
            }
            i2c1_unlock();
            if (r) return true;
        }
        break;
        #endif     
    case PORT_SAT_NUM:
        if (inputs.gnss_enable)
        {
            getSAT(inputs);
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
            getSAT(inputs);
            return true;
        }
        else
        {
            log_d("Not enable GNSS");
        }
        break;
    case PORT_SHT_I2C0:
        if (inputs.i2c_enable && i2c0_lock())
        {
            bool r = sht != NULL && getSHT_I2C(inputs, *sht, port);
            i2c0_unlock();
            if (r) return true;
        }
        break;
        #if SOC_I2C_NUM > 1
    case PORT_SHT_I2C1:
        if (inputs.i2c1_enable && i2c1_lock())
        {
            bool r = sht != NULL && getSHT_I2C(inputs, *sht, port);
            i2c1_unlock();
            if (r) return true;
        }
        break;
        #endif
    case PORT_AHT20_I2C0:
        if (inputs.i2c_enable && i2c0_lock())
        {
            bool r = aht != NULL && getAHT20_I2C(inputs, *aht, port);
            i2c0_unlock();
            if (r) return true;
        }
        break;
        #if SOC_I2C_NUM > 1
    case PORT_AHT20_I2C1:
        if (inputs.i2c1_enable && i2c1_lock())
        {
            bool r = aht != NULL && getAHT20_I2C(inputs, *aht, port);
            i2c1_unlock();
            if (r) return true;
        }
        break;
        #endif 
    case PORT_MCP342x_I2C0:
        if (inputs.i2c_enable && i2c0_lock())
        {
            bool r = mcp342x != NULL && getMCP342x_I2C(inputs, *mcp342x, cfgIdx);
            i2c0_unlock();
            if (r) return true;
        }
        break;

    case PORT_ADS1115_I2C0:
        if (inputs.i2c_enable && i2c0_lock())
        {
            bool r = ads != NULL && getADS1115_I2C(inputs, *ads, cfgIdx);
            i2c0_unlock();
            if (r) return true;
        }
        break;

        // #if SOC_I2C_NUM > 1
        // case PORT_MCP342x_I2C1:
        // if (inputs.i2c1_enable)
        // {

        //     if (getMCP342x_I2C(inputs, *mcp342x, port))
        //         return true;
        // }
        // break;  
        // #endif
    case PORT_BATTERY:
        getBAT(inputs, port);
        return true;
        break;
    case PORT_CPU_TEMP:
        getCPU_TEMP(inputs, port);
        break;
    case PORT_CNT_0:
        sampleCounter(inputs, port, cnt0);
        return true;
        break;
    case PORT_CNT_1:
        sampleCounter(inputs, port, cnt1);
        return true;
        break;
    case PORT_LOGIC:
        getLOGIC(inputs, port);
        return true;
        break; 
    case PORT_DS1820:
        if(inputs.onewire_enable){
            getDS1820(inputs, port);
            return true;
        }
        break; 
          
    default:
        log_d("Sensor Not config");
        break;
    }

    return false;
}

// void taskCounter(void *pvParameters)
// {
//     for (;;)
//     {
//         vTaskDelay(10 / portTICK_PERIOD_MS);
//     }

// }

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

void sensorInvalidate()
{
    // The loop may touch runtime data only while owning a parked/stopped worker.
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        sen[i].visable = false;
        sen[i].timeSample = 0;
    }
}

static void resetChangedRows(const SensorRowChanges &changes)
{
    if (!changes.identity)
        return;
    const unsigned long nextTick = millis() + 10000UL;
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        const uint16_t bit = uint16_t(1) << i;
        if (!(changes.identity & bit))
            continue;
        SensorData &row = sen[i];
        if (!(changes.preserveRain & bit))
            row = SensorData{};
        else
        {
            row.visable = false;
            row.timeSample = 0;
            row.timeAvg = 0;
            row.sum = 0;
            row.counter = 0;
        }
        row.timeTick = nextTick;
    }
}

static void resetRuntime(bool resetAll)
{
    sensorInvalidate();
    if (resetAll)
    {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
        {
            sen[i].counter = 0;
            sen[i].sum = 0;
            sen[i].timeAvg = 0;
            sen[i].timeTick = millis() + (10 * 1000);
        }
    }
}

static bool sensorInit(const SensorInputs &inputs, bool resetAll, SensorInitProgress &progress)
{
    if (!progress.pending || resetAll)
    {
        // Reset runtime only when starting a new full or warm initialization.
        resetRuntime(resetAll);
        progress = {0, true, resetAll};
    }
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (fw::sensor::resetRequested())
            return false;
        const uint16_t bit = uint16_t(1) << i;
        if ((progress.attemptedRows & bit) || !inputs.sensor[i].enable)
            continue;

        uint8_t port = inputs.sensor[i].port;
        switch (port)
        {
        case PORT_ADC:
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            break;
        case PORT_CNT_0:
            pinMode(inputs.sensor[i].address, INPUT);
            attachInterrupt(inputs.sensor[i].address, pulse_ch0, RISING);
            break;
        case PORT_CNT_1:
            pinMode(inputs.sensor[i].address, INPUT);
            attachInterrupt(inputs.sensor[i].address, pulse_ch1, RISING);
            break;
        case PORT_BME280_I2C0:
            if (inputs.i2c_enable && i2c0_lock())
            {
                if (bme == NULL) {
                    bme = new Adafruit_BME280();
                    if (!bme->begin(inputs.sensor[i].address, &Wire)) // 0x76=118,0x77=119
                    {
                        log_d("Could not find a valid BME280 sensor, check wiring, address, sensor ID!");
                        log_d("SensorID was: 0x%0X", bme->sensorID());
                        log_d("ID of 0xFF probably means a bad address, a BMP 180 or BMP 085");
                        log_d("ID of 0x56-0x58 represents a BMP 280,");
                        log_d("ID of 0x60 represents a BME 280.");
                        log_d("ID of 0x61 represents a BME 680.");
                    }
                }
                i2c0_unlock();
            }
            break;
            #if SOC_I2C_NUM > 1
        case PORT_BME280_I2C1:
            if (inputs.i2c1_enable && i2c1_lock())
            {
                if (bme == NULL) {
                    bme = new Adafruit_BME280();
                    if (!bme->begin(inputs.sensor[i].address, &Wire1))
                    {
                        log_d("Could not find a valid BME280 sensor, check wiring, address, sensor ID!");
                        log_d("SensorID was: 0x%0X", bme->sensorID());
                        log_d("ID of 0xFF probably means a bad address, a BMP 180 or BMP 085");
                        log_d("ID of 0x56-0x58 represents a BMP 280,");
                        log_d("ID of 0x60 represents a BME 280.");
                        log_d("ID of 0x61 represents a BME 680.");
                    }
                }
                i2c1_unlock();
            }
            break;
            #endif
        case PORT_BMP280_I2C0:
            if (inputs.i2c_enable && i2c0_lock())
            {
                if (bmp280 == NULL) {
                    bmp280 = new Adafruit_BMP280(&Wire);
                    if (!bmp280->begin(inputs.sensor[i].address))
                    {
                        log_d("Could not find a valid BMP280 sensor, check wiring, address, sensor ID!");
                        log_d("SensorID was: 0x%0X", bmp280->sensorID());
                        log_d("ID of 0xFF probably means a bad address, a BMP 180 or BMP 085");
                        log_d("ID of 0x56-0x58 represents a BMP 280,");
                        log_d("ID of 0x60 represents a BME 280.");
                        log_d("ID of 0x61 represents a BME 680.");
                    }
                }
                i2c0_unlock();
            }
            break;
            #if SOC_I2C_NUM > 1
        case PORT_BMP280_I2C1:
            if (inputs.i2c1_enable && i2c1_lock())
            {
                if (bmp280 == NULL) {
                    bmp280 = new Adafruit_BMP280(&Wire1);
                    if (!bmp280->begin(inputs.sensor[i].address))
                    {
                        log_d("Could not find a valid BMP280 sensor, check wiring, address, sensor ID!");
                        log_d("SensorID was: 0x%0X", bmp280->sensorID());
                        log_d("ID of 0xFF probably means a bad address, a BMP 180 or BMP 085");
                        log_d("ID of 0x56-0x58 represents a BMP 280,");
                        log_d("ID of 0x60 represents a BME 280.");
                        log_d("ID of 0x61 represents a BME 680.");
                    }
                }
                i2c1_unlock();
            }
            break;
            #endif
        case PORT_SI7021_I2C0:
            if (inputs.i2c_enable && i2c0_lock())
            {
                if (Si7021 == NULL) {
                    Si7021 = new Adafruit_Si7021(&Wire);
                    if (!Si7021->begin())
                        log_d("Could not find a valid SI7021 sensor, check wiring, address, sensor ID!");
                }
                i2c0_unlock();
            }
            break;
            #if SOC_I2C_NUM > 1
        case PORT_SI7021_I2C1:
            if (inputs.i2c1_enable)
            {
                if (Si7021 != NULL)
                    break;
                Si7021 = new Adafruit_Si7021(&Wire1);
                if (!Si7021->begin())
                {
                    log_d("Could not find a valid SI7021 sensor, check wiring, address, sensor ID!");
                }
            }
            else
            {
                log_d("Not enable I2C1 port");
            }
            break;
            #endif
        case PORT_CCS811_I2C0:
            if (inputs.i2c_enable && i2c0_lock())
            {
                if (ccs == NULL) {
                    ccs = new Adafruit_CCS811();
                    if (ccs->begin(inputs.sensor[i].address, &Wire))
                        ccs->setTempOffset(0);
                    else
                        log_d("Could not find a valid CCS811 sensor, check wiring, address, sensor ID!");
                }
                i2c0_unlock();
            }
            break;
            #if SOC_I2C_NUM > 1
        case PORT_CCS811_I2C1:
            if (inputs.i2c1_enable && i2c1_lock())
            {
                if (ccs == NULL) {
                    ccs = new Adafruit_CCS811();
                    if (ccs->begin(inputs.sensor[i].address, &Wire1))
                        ccs->setTempOffset(0);
                    else
                        log_d("Could not find a valid CCS811 sensor, check wiring 1, address, sensor ID!");
                }
                i2c1_unlock();
            }
            break;
            #endif
            case PORT_INA219_I2C0:
            if (inputs.i2c_enable && i2c0_lock())
            {
                if (ina219 == NULL) {
                    ina219 = new Adafruit_INA219();
                    if (ina219->begin(&Wire))
                        ina219->setCalibration_32V_2A();
                    else
                        log_d("Could not find a valid INA219 sensor, check wiring, address, sensor ID!");
                }
                i2c0_unlock();
            }
            break;
            #if SOC_I2C_NUM > 1
        case PORT_INA219_I2C1:
            if (inputs.i2c1_enable && i2c1_lock())
            {
                if (ina219 == NULL) {
                    ina219 = new Adafruit_INA219();
                    if (ina219->begin(&Wire1))
                        ina219->setCalibration_32V_2A();
                    else
                        log_d("Could not find a valid INA219 sensor, check wiring, address, sensor ID!");
                }
                i2c1_unlock();
            }
            break;
            #endif
        case PORT_SHT_I2C0:
            if (inputs.i2c_enable && i2c0_lock())
            {
                if (sht == NULL) {
                    sht = new SHTSensor();
                    if (!sht->init(Wire))
                        log_d("Could not find a valid SHTxx sensor, check wiring, address, sensor ID!");
                }
                i2c0_unlock();
            }
            break;
            #if SOC_I2C_NUM > 1
        case PORT_SHT_I2C1:
            if (inputs.i2c1_enable && i2c1_lock())
            {
                if (sht == NULL) {
                    sht = new SHTSensor();
                    if (!sht->init(Wire1))
                        log_d("Could not find a valid SHTxx sensor, check wiring, address, sensor ID!");
                }
                i2c1_unlock();
            }
            break;
            #endif
        case PORT_AHT20_I2C0:
            if (inputs.i2c_enable && i2c0_lock())
            {
                if (aht == NULL) {
                    aht = new Adafruit_AHTX0();
                    if (!aht->begin(&Wire))
                        log_d("Could not find a valid AHT20 sensor, check wiring, address, sensor ID!");
                }
                i2c0_unlock();
            }
            break;
            #if SOC_I2C_NUM > 1
        case PORT_AHT20_I2C1:
            if (inputs.i2c1_enable && i2c1_lock())
            {
                if (aht == NULL) {
                    aht = new Adafruit_AHTX0();
                    if (!aht->begin(&Wire1))
                        log_d("Could not find a valid AHT20 sensor, check wiring, address, sensor ID!");
                }
                i2c1_unlock();
            }
            break;
            #endif
        case PORT_MCP342x_I2C0:
            if (inputs.i2c_enable && i2c0_lock())
            {
                if (mcp342x == NULL) {
                    mcp342x = new MCP342x(0x68); // 0x68=104,0x69=105
                    MCP342x::generalCallReset();
                    delay(1); // MC342x needs 300us to settle, wait 1ms
                    Wire.requestFrom(0x68, (uint8_t)1);
                    if (!Wire.available())
                        log_d("Could not find a valid MCP342x sensor, check wiring, address 0x68, sensor ID!");
                }
                i2c0_unlock();
            }
            break;
        case PORT_ADS1115_I2C0:
            if (inputs.i2c_enable && i2c0_lock())
            {
                if (ads == NULL) {
                    ads = new Adafruit_ADS1115();
                    ads->begin(72, &Wire); // 0x48=72,0x49=73,0x4A=74,0x4B=75
                    ads->setGain(GAIN_TWO);
                }
                i2c0_unlock();
            }
            break;
         #if SOC_I2C_NUM > 1
         case PORT_ADS1115_I2C1:
            if (inputs.i2c1_enable && i2c1_lock())
            {
                if (ads == NULL) {
                    ads = new Adafruit_ADS1115();
                    ads->begin(0x72, &Wire1); // 0x48=72,0x49=73,0x4A=74,0x4B=75
                    ads->setGain(GAIN_ONE);
                }
                i2c1_unlock();
            }
            break;
         #endif
        //     #if SOC_I2C_NUM > 1
        // case PORT_MCP342x_I2C1:
        //     if (inputs.i2c1_enable)
        //     {
        //         mcp342x = new MCP342x(0x68); // 0x68=104,0x69=105
        //           // Reset devices
        //         MCP342x::generalCallReset();
        //         delay(1); // MC342x needs 300us to settle, wait 1ms
        //         // Check device present
        //         Wire1.requestFrom(0x68, (uint8_t)1);
        //         if (!Wire1.available()) {
        //         {
        //             log_d("Could not find a valid MCP342x sensor, check wiring, address 0x68, sensor ID!");
        //         }
        //     }
        //     else
        //     {
        //         log_d("Not enable I2C1 port");
        //     }
        //     break;
        //     #endif
        case PORT_DS1820:
            // if(oneWire!=NULL)
            // {
            //     //ds1820 = new DallasTemperature(oneWire);
            //     //ds1820->begin();                
            // }else{
            //     log_d("Not enable 1-Wire port");
            // }
            break;
        }
        progress.attemptedRows |= bit;

        // The driver transaction has returned all of its resources. An edit
        // may have changed the next row or enabled one earlier in the scan.
        // Resume with the published settings; a POST still owes a full init.
        bool reset = false, changed = false;
        SensorRowChanges rowChanges{};
        if (!refreshInputs(reset, rowChanges, changed, false))
            return false;
        resetChangedRows(rowChanges);
        if (changed)
            i = -1;
    }
    progress.pending = false;
    return true;
}

void taskSensor(void *pvParameters)
{
    bool started = false;
    bool startupReady = false;
    bool hardwareReady = false;
    bool warm = false;
    SensorInitProgress initProgress;
    int dp = 0;
    log_d("Sensor Task Init");

    for (;;)
    {
        vTaskDelay(100 / portTICK_PERIOD_MS);
        if (fw::sensor::waitAtBoundary())
        {
            warm = started;
            startupReady = false;
            hardwareReady = false;
            initProgress.pending = false;
        }
        if (!pwr_status)
            continue;

        bool reset = false;
        SensorRowChanges rowChanges{};
        bool changed = false;
        const SensorInputs &inputs = activeInputs;
        if (!started)
        {
            if (!startupReady)
            {
                vTaskDelay(1000 / portTICK_PERIOD_MS);
                if (fw::sensor::waitAtBoundary() || !pwr_status)
                    continue;

#ifdef HELTEC_HTIT_TRACKER
                pinMode(2, INPUT_PULLUP);
                pinMode(1, ANALOG);
                digitalWrite(2, HIGH);
#elif defined(HELTEC_V3_GPS)
                pinMode(37, INPUT_PULLUP);
                pinMode(1, ANALOG);
                digitalWrite(37, HIGH);
#elif defined(BUOY)
                pinMode(0, ANALOG);
#endif

#if defined(T_BEAM_S3_1W)
                fanInit();
                if (fw::sensor::waitAtBoundary())
                    continue;
#endif
                startupReady = true;
            }

            if (!hardwareReady && refreshInputs(reset, rowChanges, changed))
            {
                resetChangedRows(rowChanges);
                if (inputs.i2c_enable)
                {
                    if (i2c0_lock()) {
                        Wire.begin(inputs.i2c_sda_pin, inputs.i2c_sck_pin, inputs.i2c_freq);
                        i2c0_unlock();
                    }
                }
                if (fw::sensor::waitAtBoundary())
                {
                    startupReady = false;
                    continue;
                }
#if SOC_I2C_NUM > 1
                if (inputs.i2c1_enable)
                {
                    Wire1.begin(inputs.i2c1_sda_pin, inputs.i2c1_sck_pin, inputs.i2c1_freq);
                }
                if (fw::sensor::waitAtBoundary())
                {
                    startupReady = false;
                    continue;
                }
#endif
                hardwareReady = true;
            }

            // Wire setup may outlive an edit. Capture the inputs again before
            // binding drivers.
            if (hardwareReady && refreshInputs(reset, rowChanges, changed))
            {
                resetChangedRows(rowChanges);
                if (sensorInit(inputs, !initProgress.pending || reset, initProgress))
                {
                    started = true;
                    log_d("Sensor Initialize successfully");
                }
                if (fw::sensor::waitAtBoundary())
                {
                    warm = started;
                    startupReady = false;
                    hardwareReady = false;
                    initProgress.pending = false;
                    continue;
                }
                if (started)
                    continue;
            }
        }

#if defined(T_BEAM_S3_1W)
        fanTask(); // Temperature controlled cooling fan (1 Hz).
        if (fw::sensor::waitAtBoundary())
        {
            warm = started;
            startupReady = false;
            hardwareReady = false;
            initProgress.pending = false;
            continue;
        }
#endif
        // Even a busy writer must not prevent fixed board setup, fan work or
        // parking. No new sensor transaction starts until a Read succeeds.
        if (!started || !refreshInputs(reset, rowChanges, changed))
            continue;
        resetChangedRows(rowChanges);
        if (warm || reset || initProgress.pending)
        {
            if (warm)
                initProgress.pending = false;
            const bool initialized = sensorInit(inputs, reset, initProgress);
            warm = false;
            if (fw::sensor::waitAtBoundary())
            {
                warm = true;
                initProgress.pending = false;
                continue;
            }
            if (!initialized || initProgress.full || fw::sensor::resetRequested())
                continue;
            // Warm initialization preserves the schedule. Check the inputs
            // again after the driver calls and read any already due row.
            if (!refreshInputs(reset, rowChanges, changed))
                continue;
            resetChangedRows(rowChanges);
            if (reset)
            {
                sensorInit(inputs, true, initProgress);
                if (fw::sensor::waitAtBoundary())
                {
                    warm = true;
                    initProgress.pending = false;
                }
                continue;
            }
            if (changed)
                continue;
        }

        const unsigned long tick = millis();
        bool completedTransaction = false;
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (fw::sensor::resetRequested())
                break;
            if (inputs.sensor[i].enable && tick > sen[i].timeTick)
            {
                // The previous read may have run for seconds. Check before
                // selecting another due transaction, and restart the scan
                // if its configuration has changed.
                if (completedTransaction)
                {
                    if (!refreshInputs(reset, rowChanges, changed))
                        break;
                    resetChangedRows(rowChanges);
                    if (reset)
                    {
                        // This request was consumed together with its inputs.
                        // Complete the full initialization before another read.
                        sensorInit(inputs, true, initProgress);
                        if (fw::sensor::waitAtBoundary())
                        {
                            warm = true;
                            initProgress.pending = false;
                        }
                        break;
                    }
                    if (changed)
                        break;
                }
                if (getSensor(inputs, i))
                    sen[i].timeTick = millis() + ((unsigned long)inputs.sensor[i].samplerate * 1000);
                else
                    sen[i].timeTick = millis() + (30 * 1000);
                log_d("Request getSensor [%d] for %s timeTick=%d/%d", i, inputs.sensor[i].parm,tick,sen[i].timeTick);
                completedTransaction = true;
            }
            // The driver, any gates, and the runtime update have finished.
            // A wake invalidates the old batch and its timestamp.
            if (fw::sensor::waitAtBoundary())
            {
                warm = true;
                break;
            }
        }
        if (warm || fw::sensor::resetRequested())
            continue;
        if (++dp > 100)
        {
            dp = 0;
            dispSensor(inputs);
        }
        if (fw::sensor::waitAtBoundary())
            warm = true;
    }
}
