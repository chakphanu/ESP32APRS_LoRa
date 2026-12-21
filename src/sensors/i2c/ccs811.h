#pragma once

class Adafruit_CCS811;

namespace fw::bus {
class I2cVendorLease;
}

namespace fw::sensor {
class Reading;
}

namespace fw::sensor::ccs811 {

Adafruit_CCS811 *create();
void destroy(Adafruit_CCS811 *node);
bool begin(Adafruit_CCS811 &node, const fw::bus::I2cVendorLease &lease);
enum class ReadOutcome { Failed, Succeeded, Restart };

ReadOutcome read(const Reading &reading, Adafruit_CCS811 &node, int controller);

} // namespace fw::sensor::ccs811
