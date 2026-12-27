#pragma once

#include <stdint.h>

struct SensorInputs;

namespace fw::bus {
class I2cVendorLease;
}

namespace fw::sensor {

class Reading;
struct I2cSensorSource;
enum class InitOutcome : uint8_t;
enum class ReadOutcome : uint8_t { Failed, Succeeded, Restart, NotReady };

// A family whose rows choose the address. The slots of addressed.cpp own its
// devices and hold the bus lease around each call.
struct AddressedDriver {
    void *(*create)(const bus::I2cVendorLease &lease); // Null: no memory.
    void (*destroy)(void *device);
    bool (*begin)(void *device, const bus::I2cVendorLease &lease);
    ReadOutcome (*read)(const Reading &reading, void *device, int controller,
                        const bus::I2cVendorLease &lease);
};

// Any other family on I2C keeps its own state for each controller.
struct I2cDriver {
    InitOutcome (*initialize)(const SensorInputs &inputs, I2cSensorSource source);
    bool (*read)(const Reading &reading, I2cSensorSource source);
    void (*invalidate)(int controller); // The next use begins the device again.
};

} // namespace fw::sensor
