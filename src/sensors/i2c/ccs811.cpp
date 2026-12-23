/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "ccs811.h"
#include "../devices.h"
#include "bus/i2c_device.h"
#include <Arduino.h>
#include <Adafruit_CCS811.h>
#include <new>

namespace fw::sensor::ccs811 {

// The vendor constructor leaves MEAS_MODE bits unset before begin()
// writes them. Value-initialize this type with its implicit default
// constructor to zero the base before the vendor constructor runs.
struct Device final : Adafruit_CCS811 {};
static_assert(sizeof(Device) == sizeof(Adafruit_CCS811));

// An approximation: the chip counts parts and does not know the gas. 110 g/mol is usual for
// a mixture in a room, and at 25 degrees Celsius one mole has 24.45 litres.
constexpr double microgramPerPpb = 4.5;

Device *create()
{
    return new (std::nothrow) Device();
}

void destroy(Device *node)
{
    delete node;
}

bool begin(Device &node, const fw::bus::I2cVendorLease &lease)
{
    const bool ready = node.begin(lease.address(), lease.wire());
    if (ready)
        node.setTempOffset(0);
    return ready;
}

ReadOutcome read(const Reading &reading, Device &node, int controller)
{
    if (!node.available()) {
        if (controller == 0 && node.checkError())
        {
            log_d("CCS811 Restart boot");
            return ReadOutcome::Restart;
        }
        return ReadOutcome::Failed;
    }

    if (!node.readData())
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_CO2)
            {
                reading.publish(i, Measured::ppm(node.geteCO2()));
                log_d("CCS811 Co2 %d PPM",node.geteCO2());
            }
            else if (reading.inputs.sensor[i].type == SENSOR_TVOC)
            {
                reading.publish(i, Measured::microgramPerM3(node.getTVOC() * microgramPerPpb));
            }
        }
        return ReadOutcome::Succeeded;
    }
    return ReadOutcome::Failed;
}

const AddressedDriver driver = {
    [](const fw::bus::I2cVendorLease &) -> void * { return create(); },
    [](void *device) { destroy(static_cast<Device *>(device)); },
    [](void *device, const fw::bus::I2cVendorLease &lease) {
        return begin(*static_cast<Device *>(device), lease);
    },
    [](const Reading &reading, void *device, int controller) {
        return read(reading, *static_cast<Device *>(device), controller);
    },
};

} // namespace fw::sensor::ccs811
