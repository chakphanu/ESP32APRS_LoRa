#include "bus/i2c_device.h"

#include <Wire.h>
#include <esp32-hal-i2c.h>
#include <cstring>

namespace fw::bus {

I2cLease I2cDevice::acquire(uint32_t timeoutMs) const
{
    if (mapping_ == Mapping::Power)
        return I2cLease(controller_, timeoutMs, I2cLease::Access::Power);
    if (mapping_ == Mapping::Board)
        return I2cLease(controller_, timeoutMs);
    return I2cLease(controller_, timeoutMs, mapping_ == Mapping::Requested, sda_, scl_);
}

I2cTransaction::I2cTransaction(I2cDevice device, uint32_t timeoutMs)
    : lease_(device.acquire(timeoutMs)), controller_(device.controller_), address_(device.address_)
{
}

bool I2cTransaction::readRegs(uint8_t reg, uint8_t *data, size_t length)
{
    if (!data || length == 0 || length > maxRegisterBytes)
        return false;
    auto *wire = lease_.wire();
    if (!wire)
        return false;

    uint8_t buffer[maxRegisterBytes];
    size_t received = 0;
    const auto result = i2cWriteReadNonStop(controller_, address_, &reg, 1, buffer,
                                            length, wire->getTimeOut(), &received);
    if (result != ESP_OK || received != length)
        return false;
    std::memcpy(data, buffer, length);
    return true;
}

bool I2cTransaction::writeRegs(uint8_t reg, const uint8_t *data, size_t length)
{
    if (!data || length == 0 || length > maxRegisterBytes)
        return false;
    auto *wire = lease_.wire();
    if (!wire)
        return false;

    uint8_t buffer[1 + maxRegisterBytes];
    buffer[0] = reg;
    std::memcpy(buffer + 1, data, length);
    return i2cWrite(controller_, address_, buffer, length + 1, wire->getTimeOut()) == ESP_OK;
}

I2cVendorLease::I2cVendorLease(I2cDevice device, uint32_t timeoutMs)
    : lease_(device.acquire(timeoutMs)), address_(device.address_)
{
}

} // namespace fw::bus
