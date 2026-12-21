#pragma once

namespace fw::bus {
class I2cVendorLease;
}

namespace fw::sensor {
class Reading;
}

namespace fw::sensor::ccs811 {

struct Device;
Device *create();
void destroy(Device *node);
bool begin(Device &node, const fw::bus::I2cVendorLease &lease);
enum class ReadOutcome { Failed, Succeeded, Restart };

ReadOutcome read(const Reading &reading, Device &node, int controller);

} // namespace fw::sensor::ccs811
