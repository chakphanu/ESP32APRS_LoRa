#pragma once

#include "../driver.h"
#include "../family.h"

namespace fw::sensor::ccs811 {

inline constexpr uint64_t quantities = quantitySet({SENSOR_CO2, SENSOR_TVOC});
extern const AddressedDriver driver;

struct Device;
Device *create();
void destroy(Device *node);
bool begin(Device &node, const fw::bus::I2cVendorLease &lease);
ReadOutcome read(const Reading &reading, const Device &node, int controller, const fw::bus::I2cVendorLease &lease);

} // namespace fw::sensor::ccs811
