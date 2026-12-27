/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "bmp280.h"
#include "../devices.h"
#include "bus/i2c_device.h"
#include <Arduino.h>
#include <Adafruit_BMP280.h>
#include <new>

namespace fw::sensor::bmp280 {
namespace {

Adafruit_BMP280 *create(const fw::bus::I2cVendorLease &lease)
{
    return new (std::nothrow) Adafruit_BMP280(lease.wire());
}

void destroy(Adafruit_BMP280 *node)
{
    delete node;
}

bool begin(Adafruit_BMP280 &node, const fw::bus::I2cVendorLease &lease)
{
    return node.begin(lease.address());
}

bool read(const Reading &reading, Adafruit_BMP280 &node)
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
            reading.publish(i, Measured::celsius(temperature));
            dataUpdated = true;
            log_d("BMP280: Temperature = %.2f\xC2\xB0" "C", temperature);
        }
        else if (reading.inputs.sensor[i].type == SENSOR_PRESSURE)
        {
            reading.publish(i, Measured::pascal(pressure));
            dataUpdated = true;
            log_d("BMP280: Pressure = %.2f hPa", pressure / 100.0F);
        }
    }

    return dataUpdated;
}

} // namespace

const AddressedDriver driver = {
    [](const fw::bus::I2cVendorLease &lease) -> void * { return create(lease); },
    [](void *device) { destroy(static_cast<Adafruit_BMP280 *>(device)); },
    [](void *device, const fw::bus::I2cVendorLease &lease) {
        return begin(*static_cast<Adafruit_BMP280 *>(device), lease);
    },
    [](const Reading &reading, void *device, int, const fw::bus::I2cVendorLease &) {
        return read(reading, *static_cast<Adafruit_BMP280 *>(device)) ? ReadOutcome::Succeeded
                                                            : ReadOutcome::Failed;
    },
};

} // namespace fw::sensor::bmp280
