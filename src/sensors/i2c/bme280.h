#pragma once

class Adafruit_BME280;

namespace fw::bus {
class I2cVendorLease;
}

namespace fw::sensor {
class Reading;
}

namespace fw::sensor::bme280 {

Adafruit_BME280 *create();
void destroy(Adafruit_BME280 *node);
bool begin(Adafruit_BME280 &node, const fw::bus::I2cVendorLease &lease);
bool read(const Reading &reading, Adafruit_BME280 &node);

} // namespace fw::sensor::bme280
