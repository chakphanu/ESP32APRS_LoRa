#include "commands.h"
#include "ads1115.h"
#include <Wire.h>
#include <esp32-hal-i2c.h>
#include <cassert>
#include <cstring>

namespace sensor_test {

static const Transfer &next(uint8_t bus, uint16_t address, uint32_t timeout)
{
    static uint32_t previous;
    assert(completed < expected.size());
    const auto &step = expected[completed++];
    assert(step.bus == bus && step.address == address && timeout == 50);
    assert(bus < SOC_I2C_NUM && (bus ? Wire1 : Wire).mutex.held && !settingsHeld);
    if (step.delayMs >= 0)
        assert(uint32_t(millis()) - previous == uint32_t(step.delayMs));
    previous = millis();
    return step;
}

} // namespace sensor_test

esp_err_t i2cWrite(uint8_t bus, uint16_t address, const uint8_t *data,
                   size_t length, uint32_t timeout)
{
    if (address == 0x48 || address == 0x72)
        return sensor_test::adsWrite(bus, address, data, length, timeout);
    const auto &step = sensor_test::next(bus, address, timeout);
    assert(step.readLength == 0 && step.bytes.size() == length);
    assert(!length || (data && !std::memcmp(step.bytes.data(), data, length)));
    events.push_back({length ? "i2c.send" : "i2c.probe", bus, address, (bus ? Wire1 : Wire).mutex.held, millis()});
    ioPoint("i2c.send", address);
    return step.ack ? ESP_OK : ESP_FAIL;
}

esp_err_t i2cRead(uint8_t bus, uint16_t address, uint8_t *data, size_t length,
                  uint32_t timeout, size_t *received)
{
    if (address == 0x48 || address == 0x72)
        return sensor_test::adsRead(bus, address, data, length, timeout, received);
    const auto &step = sensor_test::next(bus, address, timeout);
    assert(data && received && length && step.readLength == length);
    assert(step.bytes.size() <= length);
    if (step.ack)
        std::memcpy(data, step.bytes.data(), step.bytes.size());
    *received = step.bytes.size();
    events.push_back({"i2c.receive", bus, address, (bus ? Wire1 : Wire).mutex.held, millis()});
    ioPoint("i2c.receive", address);
    return step.ack ? ESP_OK : ESP_FAIL;
}
