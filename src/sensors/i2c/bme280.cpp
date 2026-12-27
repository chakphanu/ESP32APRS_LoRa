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

struct Sample {
    float celsius;
    float humidity;
    float pascal;
};

// The vendor API discards transfer failures. Keep the register definitions
// and calibration layout but use checked BusIO transfers for every phase.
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

    bool measure(Sample &sample)
    {
        // A normal-mode conversion can still be running when sleep is
        // requested. Wait for it before changing the oversampling settings.
        constexpr uint8_t forced = (SAMPLING_X2 << 5) | (SAMPLING_X4 << 2) | MODE_FORCED;
        if (!put(BME280_REGISTER_CONTROL, MODE_SLEEP) || !waitIdle() ||
            !put(BME280_REGISTER_CONTROLHUMID, SAMPLING_X2) ||
            !put(BME280_REGISTER_CONFIG, FILTER_X16 << 2) ||
            !put(BME280_REGISTER_CONTROL, forced))
            return false;

        // Wait for conversion startup before polling. Read all channels
        // from one shadowed register bank, without publishing partial data.
        delay(2);
        uint8_t control;
        uint8_t frame[8];
        return waitIdle() && get(BME280_REGISTER_CONTROL, &control, 1) &&
               control == (forced & 0xfc) &&
               get(BME280_REGISTER_PRESSUREDATA, frame, sizeof(frame)) && compensate(frame, sample);
    }

private:
    bool waitIdle()
    {
        // Even a preceding x16 conversion takes at most 113 ms. Bound
        // both elapsed time and attempts if the clock stops advancing.
        const uint32_t startMs = millis();
        for (int attempt = 0; attempt < 75; ++attempt) {
            uint8_t status;
            if (!get(BME280_REGISTER_STATUS, &status, 1) ||
                uint32_t(millis() - startMs) > 150 || (status & 0x01))
                return false;
            if (!(status & 0x08))
                return true;
            delay(2);
        }
        return false;
    }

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

    // Bosch BME280 compensation. Keep integer truncation for temperature
    // and humidity and widen the intermediate products before multiplying.
    bool compensate(const uint8_t *frame, Sample &sample) const
    {
        const auto adc20 = [](const uint8_t *p) {
            return (int32_t(p[0]) << 12) | (int32_t(p[1]) << 4) | (p[2] >> 4);
        };
        const int32_t pressure = adc20(frame);
        const int32_t temperature = adc20(frame + 3);
        const int32_t humidity = (int32_t(frame[6]) << 8) | frame[7];
        // Reject a reset image without discarding a real midscale reading.
        if (pressure == 0x80000 && temperature == 0x80000 && humidity == 0x8000)
            return false;

        const auto &c = _bme280_calib;
        const int64_t dt = temperature / 16 - c.dig_T1;
        const int64_t fine = (temperature / 8 - 2LL * c.dig_T1) * c.dig_T2 / 2048 +
                             (dt * dt / 4096) * c.dig_T3 / 16384;
        sample.celsius = float((fine * 5 + 128) / 256) / 100;

        // Bosch's floating-point pressure equation avoids overflow for
        // extreme trimming values. The caller converts Pa to hPa once.
        const double x = fine / 2.0 - 64000;
        const double bias = x * x * c.dig_P6 / 131072 + x * c.dig_P5 / 2 + c.dig_P4 * 65536.0;
        const double gain = (1 + (x * x * c.dig_P3 / 524288 + x * c.dig_P2) /
                                  524288 / 32768) * c.dig_P1;
        if (gain <= 0)
            return false;
        const double pa = (1048576 - pressure - bias / 4096) * 6250 / gain;
        sample.pascal = pa + (pa * pa * c.dig_P9 / 2147483648.0 +
                              pa * c.dig_P8 / 32768 + c.dig_P7) / 16;

        const int64_t dh = fine - 76800;
        const int64_t base = (humidity * 16384LL - c.dig_H4 * 1048576LL -
                              c.dig_H5 * dh + 16384) / 32768;
        const int64_t factor = (dh * c.dig_H6 / 1024) * (dh * c.dig_H3 / 2048 + 32768) / 1024;
        const int64_t h = base * (((factor + 2097152) * c.dig_H2 + 8192) / 16384);
        // Reject corrupt trims outside the signed 32-bit humidity domain
        // before squaring the normalized value.
        if (h < INT32_MIN || h > INT32_MAX)
            return false;
        const int64_t corrected = h - ((h / 32768) * (h / 32768) / 128) * c.dig_H1 / 16;
        sample.humidity = corrected <= 0 ? 0 : corrected >= 419430400 ? 100 :
                          float(corrected / 4096) / 1024;
        return true;
    }
};

bool read(const Reading &reading, Device &node)
{
    Sample sample;
    if (!node.measure(sample))
        return false;
    for (int i = 0; i < SENSOR_NUMBER; ++i) {
        if (!reading.accepts(i)) continue;
        switch (reading.inputs.sensor[i].type) {
        case SENSOR_TEMPERATURE: reading.publish(i, Measured::celsius(sample.celsius)); break;
        case SENSOR_HUMIDITY: reading.publish(i, Measured::relativeHumidity(sample.humidity)); break;
        case SENSOR_PRESSURE: reading.publish(i, Measured::pascal(sample.pascal)); break;
        }
    }
    return true;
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
