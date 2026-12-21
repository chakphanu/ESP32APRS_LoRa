#include "ccs811.h"
#include "bus/i2c_device.h"
#include <cstdio>

int main()
{
    using namespace fw::sensor::ccs811;
    for (unsigned iteration = 0; iteration < 64; ++iteration) {
        Wire = {};
        fw::bus::I2cVendorLease lease(0x5a + (iteration & 1));
        auto *device = create();
        assert(device);
        if (iteration % 3 == 0) {
            assert(!begin(*device, lease));
            assert(Wire.count == 0);
        }
        Wire.present = true;
        assert(begin(*device, lease));
        assert(Wire.count == 2);
        assert(begin(*device, lease));
        destroy(device);
        assert(Wire.count == 4);
        // New objects start idle. Reinitializing the same instance retains
        // its one-second drive mode. Neither may enable threshold interrupts.
        if (Wire.modes[0] != 0 || Wire.modes[1] != 0x10 ||
            Wire.modes[2] != 0x10 || Wire.modes[3] != 0x10) {
            std::fprintf(stderr, "Unexpected MEAS_MODE at %u: %02x %02x %02x %02x\n",
                         iteration, Wire.modes[0], Wire.modes[1], Wire.modes[2], Wire.modes[3]);
            return 1;
        }
    }
    std::puts("CCS811: 64 fresh starts and 64 reinitializations passed");
}
