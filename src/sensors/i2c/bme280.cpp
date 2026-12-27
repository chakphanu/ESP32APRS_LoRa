/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "bme280.h"
#include "../devices.h"
#include "bus/i2c_device.h"
#include <Arduino.h>
#include <Adafruit_BME280.h>
#include <new>

namespace fw::sensor::bme280 {
namespace {

// The vendor init polls im_update without a deadline, even on a failed
// transfer. Keep its compensation and measurement code, but check every
// startup transfer before allowing addressed.cpp to cache this generation.
class Device final : public Adafruit_BME280 {
public:
    bool start(const fw::bus::I2cVendorLease &lease)
    {
        // An addressed slot never changes its controller or address. The
        // base destructor releases i2c_dev when the slot is retired.
        if (!i2c_dev)
            i2c_dev = new (std::nothrow) Adafruit_I2CDevice(lease.address(), lease.wire());
        uint8_t id;
        if (!i2c_dev || !i2c_dev->begin() ||
            !get(BME280_REGISTER_CHIPID, &id, 1) || id != 0x60 ||
            !put(BME280_REGISTER_SOFTRESET, 0xb6))
            return false;

        // Retain the vendor's initial wait and poll interval. Allow up to
        // ten polls, also bounding elapsed time if the controller stalls.
        constexpr uint32_t budgetMs = 100;
        const uint32_t startMs = millis();
        for (int attempt = 0; attempt < 10; ++attempt) {
            delay(10);
            uint8_t status;
            if (!get(BME280_REGISTER_STATUS, &status, 1) ||
                uint32_t(millis() - startMs) > budgetMs)
                return false;
            if (status & 1)
                continue;

            // Default sampling after reset: x16, filter off, normal mode.
            // The first measurement calls setSampling for forced mode.
            constexpr uint8_t normal = (SAMPLING_X16 << 5) | (SAMPLING_X16 << 2) | MODE_NORMAL;
            if (!loadCalibration() || !put(BME280_REGISTER_CONTROL, MODE_SLEEP) ||
                !put(BME280_REGISTER_CONTROLHUMID, SAMPLING_X16) ||
                !put(BME280_REGISTER_CONFIG, 0) || !put(BME280_REGISTER_CONTROL, normal))
                return false;
            _sensorID = id;
            delay(100);
            return true;
        }
        return false;
    }

private:
    bool get(uint8_t reg, uint8_t *data, size_t length)
    {
        return i2c_dev->write_then_read(&reg, 1, data, length);
    }

    bool put(uint8_t reg, uint8_t value)
    {
        const uint8_t bytes[] = {reg, value};
        return i2c_dev->write(bytes, sizeof(bytes));
    }

    static uint16_t little16(const uint8_t *data)
    {
        return uint16_t(data[0]) | (uint16_t(data[1]) << 8);
    }

    bool loadCalibration()
    {
        // Bosch BME280, table 16. Do not use partial coefficients after
        // a short transfer. H4 and H5 share the two nibbles of 0xe5.
        uint8_t tp[26], h[7];
        if (!get(BME280_REGISTER_DIG_T1, tp, sizeof(tp)) ||
            !get(BME280_REGISTER_DIG_H2, h, sizeof(h)))
            return false;
        auto &c = _bme280_calib;
        c.dig_T1 = little16(tp);
        c.dig_T2 = int16_t(little16(tp + 2));
        c.dig_T3 = int16_t(little16(tp + 4));
        c.dig_P1 = little16(tp + 6);
        c.dig_P2 = int16_t(little16(tp + 8));
        c.dig_P3 = int16_t(little16(tp + 10));
        c.dig_P4 = int16_t(little16(tp + 12));
        c.dig_P5 = int16_t(little16(tp + 14));
        c.dig_P6 = int16_t(little16(tp + 16));
        c.dig_P7 = int16_t(little16(tp + 18));
        c.dig_P8 = int16_t(little16(tp + 20));
        c.dig_P9 = int16_t(little16(tp + 22));
        c.dig_H1 = tp[25];
        c.dig_H2 = int16_t(little16(h));
        c.dig_H3 = h[2];
        c.dig_H4 = int8_t(h[3]) * 16 + (h[4] & 15);
        c.dig_H5 = int8_t(h[5]) * 16 + (h[4] >> 4);
        c.dig_H6 = int8_t(h[6]);
        return true;
    }
};

bool read(const Reading &reading, Adafruit_BME280 &node)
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
                reading.publish(i, Measured::celsius(node.readTemperature()));
            }
            else if (reading.inputs.sensor[i].type == SENSOR_HUMIDITY)
            {
                reading.publish(i, Measured::relativeHumidity(node.readHumidity()));
            }
            else if (reading.inputs.sensor[i].type == SENSOR_PRESSURE)
            {
                reading.publish(i, Measured::pascal(node.readPressure()));
            }
        }
        return true;
    }
    return false;
}

} // namespace

const AddressedDriver driver = {
    [](const fw::bus::I2cVendorLease &) -> void * { return new (std::nothrow) Device(); },
    [](void *device) { delete static_cast<Device *>(device); },
    [](void *device, const fw::bus::I2cVendorLease &lease) {
        return static_cast<Device *>(device)->start(lease);
    },
    [](const Reading &reading, void *device, int, const fw::bus::I2cVendorLease &) {
        return read(reading, *static_cast<Device *>(device)) ? ReadOutcome::Succeeded
                                                            : ReadOutcome::Failed;
    },
};

} // namespace fw::sensor::bme280
