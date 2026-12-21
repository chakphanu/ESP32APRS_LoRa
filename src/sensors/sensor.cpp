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
#include "bus/uart.h"
#include "i2c_binding.h"
#include <new>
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

namespace {

// ModbusMaster invokes callbacks synchronously on the task that owns the
// transaction. Keep the lease and the callbacks alive until result copying
// has completed. A rejected nested lease must leave the current master alone.
class ModbusTransaction
{
public:
    ModbusTransaction(const SensorInputs &inputs, uint8_t slave)
        : lease_(inputs.serial, inputs.modbus_de_gpio)
    {
        if (!lease_)
            return;
        modbus.begin(slave, *lease_.stream());
        activeLease_ = &lease_;
        modbus.preTransmission(lease_.de() >= 0 ? preTransmission : nullptr);
        modbus.postTransmission(lease_.de() >= 0 ? postTransmission : nullptr);
    }

    ~ModbusTransaction()
    {
        if (lease_)
        {
            modbus.preTransmission(nullptr);
            modbus.postTransmission(nullptr);
            activeLease_ = nullptr;
        }
    }

    explicit operator bool() const { return static_cast<bool>(lease_); }

private:
    static void preTransmission() { activeLease_->setTransmit(true); }
    static void postTransmission() { activeLease_->setTransmit(false); }

    fw::bus::ModbusLease lease_;
    static fw::bus::ModbusLease *activeLease_;
};

fw::bus::ModbusLease *ModbusTransaction::activeLease_ = nullptr;

} // namespace

void fw::sensor::prepareModbus(const SensorInputs &inputs)
{
    log_d("MODBUS config");
    const ModbusTransaction transaction(inputs, inputs.modbus_address);
}

#ifdef TTGO_T_Beam_S3_SUPREME_V3
#include "board/pmu_bus.h"
#endif

static Adafruit_BME280 *bme=NULL;    // I2C
static Adafruit_BMP280 *bmp280=NULL; // I2C
static Adafruit_Si7021 *Si7021=NULL;
static Adafruit_CCS811 *ccs=NULL;
static Adafruit_INA219 *ina219=NULL;
static SHTSensor *sht=NULL; // Supported sensors:SHTC1, SHTC3, SHTW1, SHTW2, SHT3x-DIS (I2C), SHT2x, SHT85, SHT3x-ARP, SHT4x
static MCP342x *mcp342x=NULL; // Supported MCP3421, MCP3422, MCP3424, MCP3425, MCP3426, MCP3427
static Adafruit_ADS1115 *ads=NULL;  /* Use this for the 16-bit version */
static Adafruit_AHTX0 *aht=NULL;    // I2C
using fw::sensor::Reading;
using fw::sensor::ReadingMode;
using fw::sensor::InitOutcome;
using fw::sensor::I2cDriver;
using fw::sensor::I2cSensorSource;
using fw::sensor::I2cSensorBinding;
using fw::bus::I2cVendorLease;
static I2cSensorBinding i2cBindings[static_cast<size_t>(I2cDriver::Count)];
static constexpr uint32_t sensorI2cTimeoutMs = 500;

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
    // kelvin = 1 / kelvin;                                   // 1/( 1/To + 1/B * ln(R/Ro) )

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
#elif defined(HELTEC_HTIT_TRACKER)
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            digitalWrite(2, HIGH);
            delay(10);
            VBat = (double)analogReadMilliVolts(1) / 204.08F;  //390k/100k Voltage divider
            reading.sample(i, VBat + 0.285F); //Add offset 0.285V
            digitalWrite(2, LOW);
#elif defined(HELTEC_V3_GPS)
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            digitalWrite(37, HIGH);
            delay(10);
            VBat = (double)analogReadMilliVolts(1) / 204.08F;  //390k/100k Voltage divider
            reading.sample(i, VBat + 0.285F); //Add offset 0.285V
            digitalWrite(37, LOW);
#elif defined(APRS_LORA_HT)
            VBat = (double)analogReadMilliVolts(3) / 595.24F;
            reading.sample(i, VBat);
#elif defined(T_BEAM_S3_1W)
            // if(!VBat_Flag){
            //     analogReadResolution(12);
            //     analogSetAttenuation(ADC_11db);
            //     VBat = (double)analogReadMilliVolts(4) / 333.289F;    
            // }
            reading.sample(i, VBat);
#elif defined(BUOY)
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            VBat = (double)analogReadMilliVolts(0) / 595.24F;
            reading.sample(i, VBat);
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
        double val = 0;
        if (digitalRead((uint8_t)reading.inputs.sensor[i].address))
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

static void sampleCounter(const Reading &reading, volatile unsigned long &counter)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (!reading.accepts(i))
            continue;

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
}

static bool getADC(const Reading &reading)
{
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (!reading.accepts(i))
            continue;
        const auto &sensor = reading.inputs.sensor[i];
        double val = (double)analogReadMilliVolts(sensor.address);
        if (sensor.type == SENSOR_TEMPERATURE || sensor.type == SENSOR_WATER_TEMPERATURE)
        {
            TempNTC = (double)getTempNTC(val);
            reading.sample(i, TempNTC); // NTC 10K
        }
        else
        {
            reading.sample(i, val);
        }
    }
    return true;
}

static bool getBME_I2C(const Reading &reading, Adafruit_BME280 &node)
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
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_TEMPERATURE)
            {
                reading.sample(i, node.readTemperature()); // Temperature
            }
            else if (reading.inputs.sensor[i].type == SENSOR_HUMIDITY)
            {
                reading.sample(i, node.readHumidity()); // Humidity
            }
            else if (reading.inputs.sensor[i].type == SENSOR_PRESSURE)
            {
                reading.sample(i, node.readPressure() / 100.0F); // Pressure
            }
        }
        return true;
    }
    return false;
}

static bool getBMP_I2C(const Reading &reading, Adafruit_BMP280 &node)
{
    bool dataUpdated = false;

    // Check sensor ID to verify BMP280 is connected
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

    // Validate readings
    if (isnan(pressure) || isnan(temperature)) {
        log_e("BMP280: Invalid readings - Pressure: %.2f, Temperature: %.2f", pressure, temperature);
        return false;
    }

    // Check for reasonable value ranges
    if (temperature < -40 || temperature > 85) {
        log_e("BMP280: Temperature out of range: %.2f\xC2\xB0" "C (valid: -40 to +85\xC2\xB0" "C)", temperature);
        return false;
    }

    if (pressure < 30000 || pressure > 110000) {
        log_e("BMP280: Pressure out of range: %.2f Pa (valid: 30000 to 110000 Pa)", pressure);
        return false;
    }

    // Update all enabled sensors for this port
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (!reading.accepts(i)) continue;

        if (reading.inputs.sensor[i].type == SENSOR_TEMPERATURE)
        {
            reading.sample(i, temperature);
            dataUpdated = true;
            log_d("BMP280: Temperature = %.2f\xC2\xB0" "C", temperature);
        }
        else if (reading.inputs.sensor[i].type == SENSOR_PRESSURE)
        {
            reading.sample(i, pressure / 100.0F);
            dataUpdated = true;
            log_d("BMP280: Pressure = %.2f hPa", pressure / 100.0F);
        }
    }

    return dataUpdated;
}

static bool getSI7021_I2C(const Reading &reading, Adafruit_Si7021 &node)
{
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (!reading.accepts(i)) continue;
        if (reading.inputs.sensor[i].type == SENSOR_TEMPERATURE)
        {
            reading.sample(i, node.readTemperature()); // Temperature
        }
        else if (reading.inputs.sensor[i].type == SENSOR_HUMIDITY)
        {
            reading.sample(i, node.readHumidity()); // Humidity
        }
    }
    return true;
}

static bool getSHT_I2C(const Reading &reading, SHTSensor &node)
{
    node.setAccuracy(SHTSensor::SHT_ACCURACY_MEDIUM); // only supported by SHT3x
    if (node.readSample())
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_TEMPERATURE)
            {
                reading.sample(i, node.getTemperature()); // Temperature
            }
            else if (reading.inputs.sensor[i].type == SENSOR_HUMIDITY)
            {
                reading.sample(i, node.getHumidity()); // Humidity
            }
        }
        return true;
    }
    return false;
}

static bool getAHT20_I2C(const Reading &reading, Adafruit_AHTX0 &node)
{
     sensors_event_t humidity, temp;
     if (!node.getEvent(&humidity, &temp)) return false;
    for (int i = 0; i < SENSOR_NUMBER; i++)
    {
        if (!reading.accepts(i)) continue;
        if (reading.inputs.sensor[i].type == SENSOR_TEMPERATURE)
        {
            reading.sample(i, temp.temperature); // Temperature
        }
        else if (reading.inputs.sensor[i].type == SENSOR_HUMIDITY)
        {
            reading.sample(i, humidity.relative_humidity); // Humidity
        }
    }
    return true;
}

static bool getMCP342x_I2C(const Reading &reading, MCP342x &node, int idx)
{
    uint8_t port = reading.inputs.sensor[idx].address;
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
        if (!reading.accepts(idx)) return false;
        reading.sample(idx, (double)value); //update sensor value
        return true;
    }
    return false;
}

static bool getADS1115_I2C(const Reading &reading, Adafruit_ADS1115 &node, int idx)
{
    int16_t adc=0;
    uint8_t port = reading.inputs.sensor[idx].address;
    long value = 0;
    adc = node.readADC_SingleEnded(port);
    if(adc>0){
        if (reading.inputs.sensor[idx].type == SENSOR_VOLTAGE)
        {
            reading.sample(idx, node.computeVolts(adc)); // Voltage
        }else{
            reading.sample(idx, (double)adc); //update sensor value
        }
        return true;
    }

    return false;
}

static bool getCCS_I2C(const Reading &reading, Adafruit_CCS811 &node)
{
    if (!node.readData())
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_CO2)
            {
                reading.sample(i, (double)node.geteCO2()); // Co2
                log_d("CCS811 Co2 %d PPM",node.geteCO2());
            }
            else if (reading.inputs.sensor[i].type == SENSOR_TVOC)
            {
                reading.sample(i, (double)node.getTVOC()); // TVOC
            }
        }
        return true;
    }
    return false;
}

static bool getINA219_I2C(const Reading &reading, Adafruit_INA219 &node)
{
    if (node.success())
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_VOLTAGE)
            {
                reading.sample(i, node.getBusVoltage_V()); // Voltage
            }
            else if (reading.inputs.sensor[i].type == SENSOR_CURRENT)
            {
                reading.sample(i, node.getCurrent_mA()); // Current
            }
            else if (reading.inputs.sensor[i].type == SENSOR_POWER)
            {
                reading.sample(i, node.getPower_mW()); // Power
            }
        }
        return true;
    }
    return false;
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

static bool getM701Modbus(const Reading &reading, ModbusMaster &node)
{
    const uint8_t result = node.readHoldingRegisters(0x0002, 7);
    if (result == node.ku8MBSuccess)
    {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
        {
            if (!reading.accepts(i))
                continue;
            const int index = fw::sensor::modbusResponseRegister(PORT_M701, reading.inputs.sensor[i].type);
            if (index >= 0)
                reading.sample(i, node.getResponseBuffer(index));
        }
        return true;
    }
    return false;
}

static bool getM702Modbus(const Reading &reading, ModbusMaster &node)
{
    const uint8_t result = node.readHoldingRegisters(0x0006, 5);
    if (result == node.ku8MBSuccess)
    {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
        {
            if (!reading.accepts(i))
                continue;
            const int index = fw::sensor::modbusResponseRegister(PORT_M702, reading.inputs.sensor[i].type);
            if (index < 0)
                continue;
            double value = (double)node.getResponseBuffer(index);
            if (index >= 3)
                value /= 10.0f; // Temperature and humidity
            reading.sample(i, value);
        }
        return true;
    }
    return false;
}

static bool getPZEMModbus(const Reading &reading, ModbusMaster &node)
{
    uint8_t result;

    result = node.readHoldingRegisters(0x0000, 9);
    if (result == node.ku8MBSuccess)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_VOLTAGE)
            {
                double val = (double)node.getResponseBuffer(0); // Voltage 0x0000
                val *= 0.1F; //to value 0.1V
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_CURRENT)
            {
                uint32_t val32 = (uint32_t)node.getResponseBuffer(2); // Current 0x0002 MSB
                val32 <<= 16;
                val32 |= (uint32_t)node.getResponseBuffer(1); // Current 0x000 LSB
                double val = (double)val32*0.001F; //to value 0.001A
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_POWER)
            {
                uint32_t val32 = (uint32_t)node.getResponseBuffer(4); // Power 0x0004 MSB
                val32 <<= 16;
                val32 |= (uint32_t)node.getResponseBuffer(3); // Power 0x0003 LSB
                double val = (double)val32*0.1F; //to value 0.1W
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_ENERGY)
            {
                uint32_t val32 = (uint32_t)node.getResponseBuffer(6); // Energy 0x0006 MSB
                val32 <<= 16;
                val32 |= (uint32_t)node.getResponseBuffer(5); // Energy 0x0005 LSB
                double val = (double)val32; //to value 1W
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_FREQ)
            {
                double val = (double)node.getResponseBuffer(7); // Frequency 0x0007
                val *= 0.1F; //to value 0.1Hz
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_PF)
            {
                double val = (double)node.getResponseBuffer(8); // Frequency 0x0008
                val *= 0.01F; //to value 0.01
                reading.sample(i, val);
            }            
        }
        return true;
    }
    return false;
}

static bool getModbus16Bit(const Reading &reading, ModbusMaster &node, int i)
{
    uint8_t result;
    uint16_t addr = reading.inputs.sensor[i].address % 1000;
log_d("Modbus Reg=%d",addr);
    result = node.readHoldingRegisters(addr, 1);
    if (result == node.ku8MBSuccess)
    {
        if (reading.accepts(i))
        {
            double val = (double)node.getResponseBuffer(0); // 0x0000
            reading.sample(i, val);
            return true;
        }
    }
    return false;
}

static bool getModbus32Bit(const Reading &reading, ModbusMaster &node, int i)
{
    uint8_t result;
    uint16_t addr = reading.inputs.sensor[i].address % 1000;

    result = node.readHoldingRegisters(addr, 2);
    if (result == node.ku8MBSuccess)
    {
        if (reading.accepts(i))
        {
            uint32_t val32 = (uint32_t)node.getResponseBuffer(0); // MSB
            val32 <<= 16;
            val32 |= (uint32_t)node.getResponseBuffer(1); // LSB
            double val = (double)val32;                   // to value double
            reading.sample(i, val);
            return true;
        }
    }
    return false;
}

static InitOutcome initializeSht(const SensorInputs &inputs, I2cSensorSource source,
                          I2cSensorBinding &binding)
{
    // Match arduino-sht's AUTO_DETECT_SENSORS order. Each explicit type fixes
    // the library's actual address, so the lease describes every probe.
    static constexpr struct {
        SHTSensor::SHTSensorType type;
        uint8_t address;
    } candidates[] = {
        {SHTSensor::SHT4X, 0x44},
        {SHTSensor::SHT2X, 0x40},
        {SHTSensor::SHT3X, 0x44},
        {SHTSensor::SHT3X_ALT, 0x45},
        {SHTSensor::SHTC1, 0x70}
    };
    for (const auto &candidate : candidates) {
        source.address = candidate.address;
        // The autodetect library waits before each probe. Do not hold a
        // controller lock while settling.
        delay(40);
        I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
        if (!lease) {
            // Discovery did not complete. Leave the slot free for an explicit
            // initialization retry instead of retaining a partial binding.
            delete sht;
            sht = nullptr;
            binding = {};
            return InitOutcome::Attempted;
        }
        if (!sht) {
            sht = new (std::nothrow) SHTSensor(candidate.type);
            if (!sht)
                return InitOutcome::Attempted;
        }
        binding.bind(source);
        sht->mSensorType = candidate.type;
        if (sht->init(*lease.wire())) {
            // AUTO_DETECT also confirms the selected type with a second read.
            binding.ready = sht->readSample();
            return binding.ready ? InitOutcome::Succeeded : InitOutcome::Failed;
        }
    }
    return InitOutcome::Failed;
}

static InitOutcome initializeMcp(const SensorInputs &inputs, I2cSensorSource source,
                          I2cSensorBinding &binding)
{
    // MCP342x uses the global Wire controller internally, including reset.
    {
        I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
        if (!lease || lease.wire() != &Wire)
            return InitOutcome::Attempted;
        MCP342x::generalCallReset();
    }
    delay(1); // MCP342x needs 300 us to settle.
    I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    if (!lease || lease.wire() != &Wire)
        return InitOutcome::Attempted;
    mcp342x = new (std::nothrow) MCP342x(lease.address());
    if (!mcp342x)
        return InitOutcome::Attempted;
    binding.bind(source);
    auto *wire = lease.wire();
    const auto received = wire->requestFrom(lease.address(), static_cast<uint8_t>(1));
    const bool validByte = wire->available() > 0 && wire->read() >= 0;
    while (wire->available())
        wire->read();
    binding.ready = received == 1 && validByte;
    return binding.ready ? InitOutcome::Succeeded : InitOutcome::Failed;
}

static InitOutcome initializeI2cSensor(const SensorInputs &inputs, int row)
{
    const auto source = fw::sensor::i2cSensorSource(inputs.sensor[row]);
    if (source.driver == I2cDriver::Count || source.controller >= SOC_I2C_NUM)
        return InitOutcome::Attempted;
    if (!(source.controller == 0 ? inputs.i2c_enable : inputs.i2c1_enable))
        return InitOutcome::Attempted;
    auto &binding = i2cBindings[static_cast<size_t>(source.driver)];
    if (binding.occupied())
        return InitOutcome::Attempted;
    if (source.driver == I2cDriver::Sht) {
        return initializeSht(inputs, source, binding);
    }
    if (source.driver == I2cDriver::Mcp) {
        return initializeMcp(inputs, source, binding);
    }
    I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    if (!lease)
        return InitOutcome::Attempted;
    switch (source.driver) {
    case I2cDriver::Bme:
        bme = new (std::nothrow) Adafruit_BME280();
        if (!bme) return InitOutcome::Attempted;
        binding.bind(source);
        binding.ready = bme->begin(lease.address(), lease.wire());
        break;
    case I2cDriver::Bmp:
        bmp280 = new (std::nothrow) Adafruit_BMP280(lease.wire());
        if (!bmp280) return InitOutcome::Attempted;
        binding.bind(source);
        binding.ready = bmp280->begin(lease.address());
        break;
    case I2cDriver::Si:
        Si7021 = new (std::nothrow) Adafruit_Si7021(lease.wire());
        if (!Si7021) return InitOutcome::Attempted;
        binding.bind(source);
        binding.ready = Si7021->begin();
        break;
    case I2cDriver::Ccs:
        ccs = new (std::nothrow) Adafruit_CCS811();
        if (!ccs) return InitOutcome::Attempted;
        binding.bind(source);
        binding.ready = ccs->begin(lease.address(), lease.wire());
        if (binding.ready)
            ccs->setTempOffset(0);
        break;
    case I2cDriver::Ina:
        ina219 = new (std::nothrow) Adafruit_INA219();
        if (!ina219) return InitOutcome::Attempted;
        binding.bind(source);
        binding.ready = ina219->begin(lease.wire());
        if (binding.ready)
            ina219->setCalibration_32V_2A();
        break;
    case I2cDriver::Aht:
        aht = new (std::nothrow) Adafruit_AHTX0();
        if (!aht) return InitOutcome::Attempted;
        binding.bind(source);
        binding.ready = aht->begin(lease.wire());
        break;
    case I2cDriver::Ads:
        ads = new (std::nothrow) Adafruit_ADS1115();
        if (!ads) return InitOutcome::Attempted;
        binding.bind(source);
        binding.ready = ads->begin(lease.address(), lease.wire());
        ads->setGain(source.controller == 0 ? GAIN_TWO : GAIN_ONE);
        break;
    default:
        return InitOutcome::Attempted;
    }
    if (!binding.ready)
        log_d("Could not initialize I2C sensor on controller %d at 0x%02x",
              source.controller, source.address);
    return binding.ready ? InitOutcome::Succeeded : InitOutcome::Failed;
}

static bool readI2cSensor(const Reading &reading)
{
    const int row = reading.trigger();
    const auto &inputs = reading.inputs;
    auto source = fw::sensor::i2cSensorSource(inputs.sensor[row]);
    if (source.driver == I2cDriver::Count || source.controller >= SOC_I2C_NUM)
        return false;
    auto &binding = i2cBindings[static_cast<size_t>(source.driver)];
    if (!binding.occupied())
        return false;
    if (source.driver == I2cDriver::Sht)
        source.address = binding.address;
    if (!binding.matches(source))
        return false;
    // CCS811 and INA219 have existing reinitialization paths. They may
    // recover their original binding but must not publish an unready sample.
    if (!binding.ready && source.driver != I2cDriver::Ccs && source.driver != I2cDriver::Ina)
        return false;
    I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    if (!lease)
        return false;
    switch (source.driver) {
    case I2cDriver::Bme:
        return getBME_I2C(reading, *bme);
    case I2cDriver::Bmp:
        return getBMP_I2C(reading, *bmp280);
    case I2cDriver::Si:
        return getSI7021_I2C(reading, *Si7021);
    case I2cDriver::Ccs:
        if (binding.ready && ccs->available())
            return getCCS_I2C(reading, *ccs);
        if (source.controller == 0 && ccs->checkError()) {
            binding.ready = ccs->begin(lease.address(), lease.wire());
            log_d("CCS811 Restart boot");
        }
        return false;
    case I2cDriver::Ina:
        if (binding.ready && ina219->success())
            return getINA219_I2C(reading, *ina219);
        binding.ready = ina219->begin(lease.wire());
        log_d("INA219 Restart boot");
        return false;
    case I2cDriver::Sht:
        return getSHT_I2C(reading, *sht);
    case I2cDriver::Aht:
        return getAHT20_I2C(reading, *aht);
    case I2cDriver::Mcp:
        return lease.wire() == &Wire && getMCP342x_I2C(reading, *mcp342x, row);
    case I2cDriver::Ads:
        return getADS1115_I2C(reading, *ads, row);
    default:
        return false;
    }
}

static bool readModbusSensor(const Reading &reading)
{
    const auto &inputs = reading.inputs;
    const int row = reading.trigger();
    const auto &sensor = inputs.sensor[row];
    const bool generic = sensor.port == PORT_MODBUS_16 || sensor.port == PORT_MODBUS_32;
    const ModbusTransaction transaction(inputs, generic ? sensor.address / 1000 : sensor.address);
    if (!transaction)
        return false;
    switch (sensor.port)
    {
    case PORT_M701: return getM701Modbus(reading, modbus);
    case PORT_M702: return getM702Modbus(reading, modbus);
    case PORT_PZEM: return getPZEMModbus(reading, modbus);
    case PORT_MODBUS_16: return getModbus16Bit(reading, modbus, row);
    case PORT_MODBUS_32: return getModbus32Bit(reading, modbus, row);
    default: return false;
    }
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
        if(getADC(reading)){
            return true;
        }
        break;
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
        sampleCounter(reading, cnt0);
        return true;
        break;
    case PORT_CNT_1:
        sampleCounter(reading, cnt1);
        return true;
        break;
    case PORT_LOGIC:
        getLOGIC(reading);
        return true;
        break; 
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
    case PORT_ADC:
        analogReadResolution(12);
        analogSetAttenuation(ADC_11db);
        break;
    case PORT_CNT_0:
        pinMode(sensor.address, INPUT);
        attachInterrupt(sensor.address, pulse_ch0, RISING);
        break;
    case PORT_CNT_1:
        pinMode(sensor.address, INPUT);
        attachInterrupt(sensor.address, pulse_ch1, RISING);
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
#endif
}
