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
struct Device final : Adafruit_CCS811 {
    bool separateStatus = false;
};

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
    if (!node.begin(lease.address(), lease.wire()))
        return false;
    // Vendor begin() ignores the MEAS_MODE write result. An idle chip
    // never becomes ready, so verify DRIVE_MODE before caching this slot.
    Adafruit_I2CDevice io(lease.address(), lease.wire());
    const uint8_t modeReg = CCS811_MEAS_MODE;
    uint8_t mode;
    if (!io.write_then_read(&modeReg, 1, &mode, 1) ||
        (mode & 0x70) != (CCS811_DRIVE_MODE_1SEC << 4))
        return false;
    node.setTempOffset(0);
    // APP 1.0/1.1 can omit DATA_READY from the result block. Check the
    // independent STATUS register on these versions before reading a sample.
    const uint8_t reg = CCS811_FW_APP_VERSION;
    uint8_t version[2];
    if (!io.write_then_read(&reg, 1, version, sizeof(version)))
        return false;
    node.separateStatus = version[0] == 0x10 || version[0] == 0x11;
    return true;
}

ReadOutcome read(const Reading &reading, const Device &node, int controller, const fw::bus::I2cVendorLease &lease)
{
    // CCS811 v1-06, figure 17. ALG_RESULT_DATA includes the matching
    // STATUS byte. The vendor readData() also returns zero for no sample
    // and discards the transfer result, so do one checked burst instead.
    constexpr uint8_t error = 0x01;
    constexpr uint8_t dataReady = 0x08;
    constexpr uint8_t appMode = 0x80;
    const uint8_t reg = CCS811_ALG_RESULT_DATA;
    uint8_t frame[8];
    Adafruit_I2CDevice io(lease.address(), lease.wire());
    const auto fault = [&](uint8_t status) {
        // Only a direct read of ERROR_ID clears the latched error. Retain
        // the existing restart policy on the first bus.
        if (status & error) {
            const uint8_t errorReg = CCS811_ERROR_ID;
            uint8_t id;
            if (!io.write_then_read(&errorReg, 1, &id, 1))
                return ReadOutcome::Restart;
        }
        return controller == 0 || !(status & appMode) ? ReadOutcome::Restart : ReadOutcome::Failed;
    };
    if (node.separateStatus) {
        const uint8_t statusReg = CCS811_STATUS;
        uint8_t status;
        if (!io.write_then_read(&statusReg, 1, &status, 1))
            return ReadOutcome::Failed;
        if ((status & error) || !(status & appMode))
            return fault(status);
        if (!(status & dataReady))
            return ReadOutcome::NotReady;
    }
    if (!io.write_then_read(&reg, 1, frame, sizeof(frame)))
        return ReadOutcome::Failed;
    const uint8_t status = frame[4];
    if ((status & error) || !(status & appMode))
        return fault(status);
    if (!node.separateStatus && !(status & dataReady))
        return ReadOutcome::NotReady;

    const uint16_t co2 = uint16_t(frame[0] << 8) | frame[1];
    const uint16_t tvoc = uint16_t(frame[2] << 8) | frame[3];
    for (int i = 0; i < SENSOR_NUMBER; ++i) {
        if (!reading.accepts(i)) continue;
        if (reading.inputs.sensor[i].type == SENSOR_CO2)
            reading.publish(i, Measured::ppm(co2));
        else if (reading.inputs.sensor[i].type == SENSOR_TVOC)
            reading.publish(i, Measured::microgramPerM3(tvoc * microgramPerPpb));
    }
    return ReadOutcome::Succeeded;
}

const AddressedDriver driver = {
    [](const fw::bus::I2cVendorLease &) -> void * { return create(); },
    [](void *device) { destroy(static_cast<Device *>(device)); },
    [](void *device, const fw::bus::I2cVendorLease &lease) {
        return begin(*static_cast<Device *>(device), lease);
    },
    [](const Reading &reading, void *device, int controller, const fw::bus::I2cVendorLease &lease) {
        return read(reading, *static_cast<Device *>(device), controller, lease);
    },
};

} // namespace fw::sensor::ccs811
