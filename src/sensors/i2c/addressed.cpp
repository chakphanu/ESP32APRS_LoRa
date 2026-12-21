/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "addressed.h"
#include <Arduino.h>
#include <Adafruit_BME280.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_CCS811.h>
#include <new>

namespace fw::sensor {
namespace {

using fw::bus::I2cVendorLease;

// Only the sensor worker accesses these slots. A zero address marks an empty
// slot, and a zero generation marks an allocated driver that needs to begin.
// Each occupied slot owns exactly one outer driver of the tagged family.
struct Slot {
    union {
        Adafruit_BME280 *bme;
        Adafruit_BMP280 *bmp;
        Adafruit_CCS811 *ccs;
    };
    uint32_t generation;
    I2cDriver driver;
    uint8_t controller;
    uint8_t address;

    bool matches(I2cSensorSource source) const
    {
        return address != 0 && driver == source.driver &&
               controller == source.controller && address == source.address;
    }
};

Slot slots[SENSOR_NUMBER];

void release(Slot &slot)
{
    switch (slot.driver) {
    case I2cDriver::Bme: delete slot.bme; break;
    case I2cDriver::Bmp: delete slot.bmp; break;
    case I2cDriver::Ccs: delete slot.ccs; break;
    default: break;
    }
    slot = {};
}

// Called only after lease acquisition, so address and controller have
// already been validated by the device and its owner.
Slot *findOrAllocate(I2cSensorSource source, const I2cVendorLease &lease)
{
    Slot *empty = nullptr;
    for (auto &slot : slots) {
        if (slot.matches(source))
            return &slot;
        if (!slot.address && !empty)
            empty = &slot;
    }
    if (!empty)
        return nullptr;

    switch (source.driver) {
    case I2cDriver::Bme:
        empty->bme = new (std::nothrow) Adafruit_BME280();
        if (!empty->bme) return nullptr;
        break;
    case I2cDriver::Bmp:
        empty->bmp = new (std::nothrow) Adafruit_BMP280(lease.wire());
        if (!empty->bmp) return nullptr;
        break;
    case I2cDriver::Ccs:
        empty->ccs = new (std::nothrow) Adafruit_CCS811();
        if (!empty->ccs) return nullptr;
        break;
    default:
        return nullptr;
    }
    empty->driver = source.driver;
    empty->controller = static_cast<uint8_t>(source.controller);
    empty->address = lease.address();
    return empty;
}

InitOutcome ensureReady(Slot &slot, const I2cVendorLease &lease, uint32_t generation)
{
    if (slot.generation == generation)
        return InitOutcome::Succeeded;

    slot.generation = 0;
    bool ready = false;
    switch (slot.driver) {
    case I2cDriver::Bme:
        ready = slot.bme->begin(lease.address(), lease.wire());
        break;
    case I2cDriver::Bmp:
        ready = slot.bmp->begin(lease.address());
        break;
    case I2cDriver::Ccs:
        ready = slot.ccs->begin(lease.address(), lease.wire());
        if (ready)
            slot.ccs->setTempOffset(0);
        break;
    default:
        return InitOutcome::Attempted;
    }
    if (!ready) {
        log_d("Could not initialize I2C sensor on controller %d at 0x%02x",
              slot.controller, slot.address);
        return InitOutcome::Failed;
    }
    slot.generation = generation;
    return InitOutcome::Succeeded;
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

} // namespace

InitOutcome initializeAddressedI2c(const SensorInputs &inputs, I2cSensorSource source)
{
    I2cVendorLease lease(source.device(inputs), sensorI2cTimeoutMs);
    const auto generation = lease.generation();
    if (!generation)
        return InitOutcome::Attempted;
    auto *slot = findOrAllocate(source, lease);
    if (!slot)
        return InitOutcome::Attempted;
    return ensureReady(*slot, lease, generation);
}

bool readAddressedI2c(const Reading &reading, I2cSensorSource source)
{
    I2cVendorLease lease(source.device(reading.inputs), sensorI2cTimeoutMs);
    const auto generation = lease.generation();
    if (!generation)
        return false;
    auto *slot = findOrAllocate(source, lease);
    if (!slot || ensureReady(*slot, lease, generation) != InitOutcome::Succeeded)
        return false;

    switch (slot->driver) {
    case I2cDriver::Bme:
        return getBME_I2C(reading, *slot->bme);
    case I2cDriver::Bmp:
        return getBMP_I2C(reading, *slot->bmp);
    case I2cDriver::Ccs:
        if (slot->ccs->available())
            return getCCS_I2C(reading, *slot->ccs);
        if (source.controller == 0 && slot->ccs->checkError()) {
            slot->generation = 0;
            ensureReady(*slot, lease, generation);
            log_d("CCS811 Restart boot");
        }
        return false;
    default:
        return false;
    }
}

void syncAddressedI2c(const SensorInputs &inputs)
{
    for (auto &slot : slots) {
        if (!slot.address)
            continue;
        const bool busEnabled = slot.controller == 0 ? inputs.i2c_enable : inputs.i2c1_enable;
        bool retained = false;
        if (busEnabled) {
            for (const auto &row : inputs.sensor) {
                if (row.enable && slot.matches(i2cSensorSource(row))) {
                    retained = true;
                    break;
                }
            }
        }
        if (!retained)
            release(slot);
    }
}

void invalidateAddressedI2c()
{
    for (auto &slot : slots)
        slot.generation = 0;
}

} // namespace fw::sensor
