#pragma once

class Adafruit_BMP280;

namespace fw::bus {
class I2cVendorLease;
}

namespace fw::sensor {
class Reading;
}

namespace fw::sensor::bmp280 {

Adafruit_BMP280 *create(const fw::bus::I2cVendorLease &lease);
void destroy(Adafruit_BMP280 *node);
bool begin(Adafruit_BMP280 &node, const fw::bus::I2cVendorLease &lease);
bool read(const Reading &reading, Adafruit_BMP280 &node);

} // namespace fw::sensor::bmp280
