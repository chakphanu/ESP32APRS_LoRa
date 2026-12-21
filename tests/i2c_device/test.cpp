#include "bus/i2c_device.h"
#include "Wire.h"
#include "esp32-hal-i2c.h"
#include "esp32-hal-periman.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <cassert>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <type_traits>

using namespace fw::bus;

static_assert(std::is_trivially_copyable_v<I2cDevice>);
static_assert(sizeof(I2cDevice) <= 8);
static_assert(!std::is_copy_constructible_v<I2cTransaction>);
static_assert(!std::is_move_constructible_v<I2cTransaction>);
static_assert(!std::is_copy_constructible_v<I2cVendorLease>);
static_assert(!std::is_move_constructible_v<I2cVendorLease>);

namespace {
struct Pin {
    peripheral_bus_type_t type = ESP32_BUS_TYPE_INIT;
    int8_t controller = -1;
};
struct Bus {
    bool running = false;
    unsigned begins = 0;
    uint32_t clock = 0;
    uint16_t timeout = 50;
    uint8_t registers[128][256]{};
    uint8_t replies[128][8]{};
};
struct Transfer {
    bool repeatedStart;
    uint8_t controller;
    uint16_t address;
    size_t writeSize;
    uint8_t writeData[8];
    size_t readSize;
    uint32_t timeout;
};
enum class Result { Success, Nack, Timeout, ShortRead, ErrorAfterRead, Error, ZeroRead, NoReadCount };

Pin pins[40];
Bus buses[TEST_CONTROLLERS];
StaticSemaphore_t *mutexes[TEST_CONTROLLERS]{};
unsigned mutexCreates = 0;
unsigned takes = 0;
unsigned gives = 0;
TickType_t lastWait = 0;
int taskOne;
int taskTwo;
TaskHandle_t task = &taskOne;
Transfer last{};
unsigned transfers = 0;
Result nextResult = Result::Success;

void checkHeld(uint8_t controller)
{
    assert(controller < TEST_CONTROLLERS);
    assert(mutexes[controller] && mutexes[controller]->holder == task);
}

void checkClean()
{
    for (auto mutex : mutexes)
        assert(!mutex || !mutex->holder);
}

void expectTransfer(bool repeated, int controller, int address,
                    std::initializer_list<uint8_t> data, size_t readSize)
{
    assert(last.repeatedStart == repeated);
    assert(last.controller == controller && last.address == address);
    assert(last.writeSize == data.size() && last.readSize == readSize);
    if (data.size() != 0)
        assert(std::memcmp(last.writeData, data.begin(), data.size()) == 0);
    assert(last.timeout == buses[controller].timeout);
}

void expectRejected(I2cDevice device, I2cStatus status)
{
    const unsigned before = transfers;
    uint8_t value = 0xCD;
    {
        I2cTransaction tx(device, 500);
        assert(!tx && tx.status() == status);
        assert(tx.generation() == 0);
        assert(!tx.readRegs(0, &value, 1));
        assert(!tx.writeRegs(0, &value, 1));
        assert(!tx.probe());
        assert(!tx.send(&value, 1));
        assert(!tx.receive(&value, 1));
        assert(value == 0xCD);
    }
    {
        I2cVendorLease vendor(device, 500);
        assert(!vendor && vendor.status() == status);
        assert(vendor.wire() == nullptr && vendor.address() == 0);
        assert(vendor.generation() == 0);
    }
    assert(transfers == before);
}

void preflight()
{
    const auto rtc = I2cDevice::approved(0, 0x51);
    assert(rtc.isBound());
    expectRejected(rtc, I2cStatus::MutexUnavailable);
    assert(initializeI2cOwners());
    expectRejected(rtc, I2cStatus::NotApproved);

    const unsigned before = takes;
    expectRejected(I2cDevice(), I2cStatus::Disabled);
    for (int address : {-1, 0, 7, 0x78, 0x7F, 0x80, 0x151,
                        std::numeric_limits<int>::max()}) {
        const auto board = I2cDevice::approved(0, address);
        const auto settings = I2cDevice::requested(0, address, true, 8, 9);
        assert(!board.isBound() && !settings.isBound());
        expectRejected(board, I2cStatus::Disabled);
        expectRejected(settings, I2cStatus::Disabled);
    }
    for (int controller : {-1, 128, 256, std::numeric_limits<int>::max()}) {
        const auto device = I2cDevice::approved(controller, 0x51);
        assert(!device.isBound());
        expectRejected(device, I2cStatus::Disabled);
    }
    for (int pin : {-1, 128, 264, std::numeric_limits<int>::max()}) {
        const auto device = I2cDevice::requested(0, 0x51, true, pin, 9);
        assert(!device.isBound());
        expectRejected(device, I2cStatus::Disabled);
        const auto other = I2cDevice::requested(0, 0x51, true, 8, pin);
        assert(!other.isBound());
        expectRejected(other, I2cStatus::Disabled);
    }
    expectRejected(I2cDevice::requested(0, 0x51, false, -1, -1), I2cStatus::Disabled);
    expectRejected(I2cDevice::requested(0, 0x51, false, 8, 9), I2cStatus::Disabled);
    expectRejected(I2cDevice::requested(0, 0x51, true, 8, 8), I2cStatus::InvalidPins);
    expectRejected(I2cDevice::requested(0, 0x51, true, 24, 9), I2cStatus::InvalidPins);
    expectRejected(I2cDevice::approved(TEST_CONTROLLERS, 0x51), I2cStatus::Unsupported);
    assert(takes == before);
    assert(buses[0].begins == 0 && transfers == 0);
    checkClean();
}

void registers()
{
    assert(approveI2c(0, true, 8, 9, 400000) == I2cStatus::Ready);
    const auto rtc = I2cDevice::approved(0, 0x51);
    auto pmu = I2cDevice::requested(0, 0x75, true, 8, 9);
    assert(rtc.isBound() && pmu.isBound());

    {
        I2cTransaction tx(rtc, 200);
        assert(tx && tx.status() == I2cStatus::Ready && lastWait == 20);
        assert(tx.generation() == 1);
        const uint8_t written[7] = {0x59, 0x58, 0x12, 0x03, 0x31, 0x01, 0x26};
        assert(tx.writeRegs(0x02, written, 7));
        expectTransfer(false, 0, 0x51, {0x02, 0x59, 0x58, 0x12, 0x03, 0x31, 0x01, 0x26}, 0);
        uint8_t read[7]{};
        assert(tx.readRegs(0x02, read, 7));
        expectTransfer(true, 0, 0x51, {0x02}, 7);
        assert(std::memcmp(written, read, 7) == 0);

        // The same lease covers the complete read-modify-write.
        const unsigned acquired = takes;
        const unsigned released = gives;
        buses[0].registers[0x51][0] = 0x35;
        uint8_t control = 0;
        assert(tx.readRegs(0, &control, 1) && control == 0x35);
        expectTransfer(true, 0, 0x51, {0}, 1);
        control &= ~0x20;
        assert(tx.writeRegs(0, &control, 1));
        expectTransfer(false, 0, 0x51, {0, 0x15}, 0);
        assert(takes == acquired && gives == released);
        expectRejected(pmu, I2cStatus::NestedLease);
        task = &taskTwo;
        expectRejected(pmu, I2cStatus::Busy);
        assert(lastWait == 50);
        // A transaction cannot be used by another task.
        const unsigned before = transfers;
        assert(!tx && !tx.writeRegs(0, &control, 1) && !tx.readRegs(0, &control, 1));
        assert(!tx.probe() && !tx.send(&control, 1) && !tx.receive(&control, 1));
        assert(control == 0x15);
        assert(tx.generation() == 0);
        assert(transfers == before);
        task = &taskOne;
        assert(tx.generation() == 1);
    }
    checkClean();

    {
        I2cTransaction tx(pmu, 200);
        assert(tx);
        // Replacing a binding cannot redirect a live transaction.
        pmu = I2cDevice::approved(0, 0x76);
        uint8_t value = 0xAB;
        buses[0].timeout = 73;
        assert(tx.writeRegs(0, &value, 1));
        expectTransfer(false, 0, 0x75, {0, 0xAB}, 0);
        value = 0;
        assert(tx.readRegs(0, &value, 1) && value == 0xAB);
        expectTransfer(true, 0, 0x75, {0}, 1);
        assert(buses[0].registers[0x51][0] == 0x15);
    }
    checkClean();

    expectRejected(I2cDevice::requested(0, 0x51, true, 9, 8), I2cStatus::PinConflict);
    expectRejected(I2cDevice::requested(0, 0x51, false, 8, 9), I2cStatus::Disabled);
    assert(buses[0].begins == 1);
}

void readFailures()
{
    const auto rtc = I2cDevice::approved(0, 0x51);
    for (Result result : {Result::Nack, Result::Timeout, Result::ShortRead, Result::ErrorAfterRead}) {
        {
            I2cTransaction tx(rtc, 200);
            uint8_t output[7];
            std::memset(output, 0xCD, sizeof(output));
            nextResult = result;
            assert(!tx.readRegs(2, output, sizeof(output)));
            assert(tx.generation() == 1);
            for (auto byte : output)
                assert(byte == 0xCD);
            assert(nextResult == Result::Success);
        }
        checkClean();
        {
            I2cTransaction retry(rtc, 200);
            uint8_t output[7]{};
            assert(retry.readRegs(2, output, sizeof(output)));
            assert(output[0] == 0x59 && output[6] == 0x26);
        }
        checkClean();
    }
    for (Result result : {Result::Nack, Result::Timeout}) {
        {
            I2cTransaction tx(rtc, 200);
            nextResult = result;
            uint8_t value = 0xAA;
            assert(!tx.writeRegs(0, &value, 1));
            assert(tx.generation() == 1);
            assert(nextResult == Result::Success);
        }
        checkClean();
        {
            I2cTransaction retry(rtc, 200);
            uint8_t value = 0;
            assert(retry.readRegs(0, &value, 1) && value == 0x15);
        }
        checkClean();
    }

    {
        I2cTransaction tx(rtc, 200);
        const unsigned before = transfers;
        uint8_t value = 0;
        for (size_t size : {size_t(0), size_t(8), std::numeric_limits<size_t>::max()}) {
            assert(!tx.readRegs(0, &value, size));
            assert(!tx.writeRegs(0, &value, size));
        }
        assert(!tx.readRegs(0, nullptr, 1));
        assert(!tx.writeRegs(0, nullptr, 1));
        assert(transfers == before);
    }
    checkClean();
}

void vendorAndAddressIsolation()
{
    {
        I2cVendorLease vendor(I2cDevice::requested(0, 0x76, true, 8, 9), 200);
        assert(vendor && vendor.status() == I2cStatus::Ready);
        assert(vendor.wire() == &Wire && vendor.address() == 0x76);
        assert(vendor.generation() == 1);
        expectRejected(I2cDevice::approved(0, 0x77), I2cStatus::NestedLease);
        task = &taskTwo;
        assert(!vendor && vendor.wire() == nullptr && vendor.address() == 0);
        assert(vendor.generation() == 0);
        task = &taskOne;
        assert(vendor && vendor.wire() == &Wire && vendor.address() == 0x76);
        assert(vendor.generation() == 1);
    }
    checkClean();
    for (int address : {0x08, 0x76, 0x77}) {
        I2cTransaction tx(I2cDevice::approved(0, address), 200);
        uint8_t value = static_cast<uint8_t>(address);
        assert(tx.writeRegs(0, &value, 1));
        expectTransfer(false, 0, address, {0, value}, 0);
    }
    for (int address : {0x08, 0x76, 0x77}) {
        I2cTransaction tx(I2cDevice::approved(0, address), 200);
        uint8_t value = 0;
        assert(tx.readRegs(0, &value, 1) && value == address);
    }

#if TEST_CONTROLLERS == 2
    assert(approveI2c(1, true, 6, 7, 100000) == I2cStatus::Ready);
    {
        I2cTransaction first(I2cDevice::approved(0, 0x76), 200);
        assert(first);
        assert(first.generation() == 1);
        expectRejected(I2cDevice::approved(1, 0x76), I2cStatus::NestedLease);
        task = &taskTwo;
        {
            I2cTransaction second(I2cDevice::requested(1, 0x76, true, 6, 7), 200);
            assert(second.generation() == 1);
            uint8_t value = 0x99;
            assert(second.writeRegs(0, &value, 1));
            expectTransfer(false, 1, 0x76, {0, 0x99}, 0);
            value = 0;
            assert(second.readRegs(0, &value, 1) && value == 0x99);
            expectTransfer(true, 1, 0x76, {0}, 1);
        }
        task = &taskOne;
        uint8_t value = 0;
        assert(first.readRegs(0, &value, 1) && value == 0x76);
        expectTransfer(true, 0, 0x76, {0}, 1);
    }
    {
        I2cVendorLease second(I2cDevice::approved(1, 0x76), 200);
        assert(second && second.wire() == &Wire1 && second.address() == 0x76);
        assert(second.generation() == 1);
    }
#else
    expectRejected(I2cDevice::requested(1, 0x76, true, 6, 7), I2cStatus::Unsupported);
#endif
    checkClean();
}

void readinessLoss()
{
    const auto rtc = I2cDevice::approved(0, 0x51);
    buses[0].running = false;
    pins[8] = {};
    pins[9] = {};
    // Acquisition checks actual readiness again, even for a bound device.
    unsigned before = transfers;
    {
        I2cTransaction tx(rtc, 200);
        uint8_t value = 0xCD;
        assert(!tx && tx.status() == I2cStatus::BusLost);
        assert(tx.generation() == 0);
        assert(!tx.readRegs(0, &value, 1) && value == 0xCD);
        assert(!tx.probe() && !tx.send(&value, 1) && !tx.receive(&value, 1));
        assert(value == 0xCD);
    }
    expectRejected(rtc, I2cStatus::RecoveryRequired);
    assert(transfers == before && buses[0].begins == 1);
    assert(recoverI2c(0, 200) == I2cStatus::Ready);
    {
        I2cTransaction retry(rtc, 200);
        assert(retry.generation() == 2);
        uint8_t value = 0;
        assert(retry.readRegs(0, &value, 1) && value == 0x15);
        assert(retry.probe());
        expectTransfer(false, 0, 0x51, {}, 0);
        assert(retry.generation() == 2);
    }
    {
        I2cVendorLease vendor(rtc, 200);
        assert(vendor.generation() == 2);
    }
#if TEST_CONTROLLERS == 2
    {
        I2cVendorLease second(I2cDevice::approved(1, 0x76), 200);
        assert(second.generation() == 1);
    }
#endif
    checkClean();
}

void commandStops(int controller)
{
    constexpr int address = 0x38;
    static_assert(I2cTransaction::maxTransferBytes == 8);
    const auto device = I2cDevice::approved(controller, address);
    auto &bus = buses[controller];
    const unsigned begins = bus.begins;
    bus.timeout = static_cast<uint16_t>(73 + controller);
    const uint8_t command[8] = {0xAC, 0x33, 0x00, 0x15, 0x26, 0x37, 0x48, 0xFF};
    const uint8_t reply[8] = {0x18, 0x2E, 0x34, 0x45, 0x56, 0x6A, 0x7B, 0x80};
    std::memcpy(bus.replies[address], reply, sizeof(reply));
    const unsigned acquired = takes;
    const unsigned released = gives;
    {
        I2cTransaction tx(device, 200);
        assert(tx && tx.generation() == 1 && lastWait == 20);
        const unsigned before = transfers;
        assert(tx.probe());
        expectTransfer(false, controller, address, {}, 0);
        assert(transfers == before + 1);
        for (size_t length = 1; length <= sizeof(command); ++length) {
            assert(tx.send(command, length));
            assert(!last.repeatedStart && last.controller == controller && last.address == address);
            assert(last.writeSize == length && last.readSize == 0);
            assert(last.timeout == bus.timeout);
            assert(std::memcmp(last.writeData, command, length) == 0);
            assert(transfers == before + 1 + length);
        }
        assert(takes == acquired + 1 && gives == released);
        assert(tx.generation() == 1);
    }
    checkClean();
    // A conversion wait can occur between independent STOP-terminated operations.
    {
        I2cTransaction tx(device, 200);
        assert(tx && tx.generation() == 1);
        const unsigned before = transfers;
        uint8_t output[10];
        for (size_t length = sizeof(reply); length > 0; --length) {
            std::memset(output, 0xCD, sizeof(output));
            assert(tx.receive(output + 1, length));
            expectTransfer(false, controller, address, {}, length);
            assert(std::memcmp(output + 1, reply, length) == 0);
            assert(output[0] == 0xCD);
            for (size_t index = length + 1; index < sizeof(output); ++index)
                assert(output[index] == 0xCD);
            assert(transfers == before + sizeof(reply) + 1 - length);
        }
        assert(takes == acquired + 2 && gives == released + 1);
        assert(tx.generation() == 1);
    }
    checkClean();
    assert(takes == acquired + 2 && gives == released + 2);
    assert(bus.begins == begins);

    {
        I2cTransaction tx(device, 200);
        const unsigned before = transfers;
        uint8_t value = 0xCD;
        for (size_t length : {size_t(0), size_t(9), std::numeric_limits<size_t>::max()}) {
            assert(!tx.send(&value, length));
            assert(!tx.receive(&value, length));
        }
        assert(!tx.send(nullptr, 1));
        assert(!tx.receive(nullptr, 1));
        assert(value == 0xCD && transfers == before);
    }
    checkClean();

    for (Result result : {Result::Nack, Result::Timeout, Result::Error}) {
        {
            I2cTransaction tx(device, 200);
            const unsigned before = transfers;
            nextResult = result;
            assert(!tx.probe());
            expectTransfer(false, controller, address, {}, 0);
            assert(transfers == before + 1 && nextResult == Result::Success);
            nextResult = result;
            assert(!tx.send(command, 3));
            expectTransfer(false, controller, address, {0xAC, 0x33, 0x00}, 0);
            assert(transfers == before + 2 && nextResult == Result::Success);
            assert(tx.generation() == 1);
        }
        checkClean();
        {
            I2cTransaction retry(device, 200);
            assert(retry.probe());
            assert(retry.send(command, 3));
        }
        checkClean();
    }
    for (Result result : {Result::Nack, Result::Timeout, Result::Error, Result::ShortRead,
                          Result::ZeroRead, Result::NoReadCount, Result::ErrorAfterRead}) {
        {
            I2cTransaction tx(device, 200);
            uint8_t output[10];
            std::memset(output, 0xCD, sizeof(output));
            const unsigned before = transfers;
            nextResult = result;
            assert(!tx.receive(output + 1, sizeof(reply)));
            expectTransfer(false, controller, address, {}, sizeof(reply));
            assert(transfers == before + 1 && nextResult == Result::Success);
            for (auto byte : output)
                assert(byte == 0xCD);
            assert(tx.generation() == 1);
        }
        checkClean();
        {
            I2cTransaction retry(device, 200);
            uint8_t output[8]{};
            assert(retry.receive(output, sizeof(output)));
            assert(std::memcmp(output, reply, sizeof(reply)) == 0);
        }
        checkClean();
    }
    assert(bus.begins == begins);
}

void powerAdmission()
{
    const auto pmu = I2cDevice::power(0, 0x34);
    const auto sameAddress = I2cDevice::approved(0, 0x34);
    const auto requested = I2cDevice::requested(0, 0x34, true, 8, 9);
    assert(pmu.isBound());
    expectRejected(I2cDevice::power(0, 0x78), I2cStatus::Disabled);
    expectRejected(I2cDevice::power(-1, 0x34), I2cStatus::Disabled);
    expectRejected(I2cDevice::power(TEST_CONTROLLERS, 0x34), I2cStatus::Unsupported);
    {
        I2cVendorLease vendor(pmu, 200);
        assert(vendor && vendor.wire() == &Wire && vendor.address() == 0x34);
    }
    {
        I2cPause pause;
        assert(pause);
        checkClean();
        expectRejected(sameAddress, I2cStatus::Paused);
        expectRejected(requested, I2cStatus::Paused);
        const unsigned before = takes;
        task = &taskTwo;
        expectRejected(pmu, I2cStatus::Paused);
        assert(takes == before);
        task = &taskOne;
        {
            I2cVendorLease vendor(pmu, 200);
            assert(vendor && vendor.address() == 0x34);
            assert(vendor.generation() == 2);
            expectRejected(pmu, I2cStatus::NestedLease);
            task = &taskTwo;
            assert(!vendor && vendor.address() == 0);
            assert(vendor.generation() == 0);
            expectRejected(pmu, I2cStatus::Paused);
            task = &taskOne;
            assert(vendor.generation() == 2);
        }
        {
            I2cTransaction tx(pmu, 0);
            uint8_t value = 0xC5;
            assert(tx && tx.writeRegs(0, &value, 1));
            value = 0;
            assert(tx.readRegs(0, &value, 1) && value == 0xC5);
            assert(tx.probe() && tx.send(&value, 1));
            assert(tx.receive(&value, 1));
        }
        checkClean();
        pause.commit();
    }
    expectRejected(sameAddress, I2cStatus::Paused);
    {
        I2cVendorLease vendor(pmu, 0);
        assert(vendor);
        assert(vendor.generation() == 2);
    }
    assert(resumeI2c());
    task = &taskTwo;
    {
        I2cVendorLease vendor(pmu, 0);
        assert(vendor);
        assert(vendor.generation() == 2);
    }
    task = &taskOne;
    checkClean();
}
} // namespace

TwoWire Wire(0);
#if TEST_CONTROLLERS == 2
TwoWire Wire1(1);
#endif

bool TwoWire::begin(int sda, int scl, uint32_t clockHz)
{
    checkHeld(controller_);
    Bus &bus = buses[controller_];
    ++bus.begins;
    bus.running = true;
    bus.clock = clockHz;
    pins[sda] = {ESP32_BUS_TYPE_I2C_MASTER_SDA, static_cast<int8_t>(controller_)};
    pins[scl] = {ESP32_BUS_TYPE_I2C_MASTER_SCL, static_cast<int8_t>(controller_)};
    return true;
}
uint32_t TwoWire::getClock()
{
    checkHeld(controller_);
    return buses[controller_].clock;
}
uint16_t TwoWire::getTimeOut()
{
    checkHeld(controller_);
    return buses[controller_].timeout;
}

bool i2cIsInit(uint8_t controller)
{
    checkHeld(controller);
    return buses[controller].running;
}
esp_err_t i2cWrite(uint8_t controller, uint16_t address, const uint8_t *data,
                   size_t size, uint32_t timeout)
{
    checkHeld(controller);
    assert(buses[controller].running && address >= 0x08 && address <= 0x77);
    assert((size == 0 && !data) || (data && size >= 1 && size <= sizeof(last.writeData)));
    last = {false, controller, address, size, {}, 0, timeout};
    if (size != 0)
        std::memcpy(last.writeData, data, size);
    ++transfers;
    const auto result = nextResult;
    nextResult = Result::Success;
    if (result == Result::Nack || result == Result::Error)
        return ESP_FAIL;
    if (result == Result::Timeout)
        return ESP_ERR_TIMEOUT;
    assert(result == Result::Success);
    for (size_t i = 1; i < size; ++i)
        buses[controller].registers[address][static_cast<uint8_t>(data[0] + i - 1)] = data[i];
    return ESP_OK;
}
esp_err_t i2cRead(uint8_t controller, uint16_t address, uint8_t *data,
                  size_t size, uint32_t timeout, size_t *readCount)
{
    checkHeld(controller);
    assert(buses[controller].running && address >= 0x08 && address <= 0x77);
    assert(data && readCount && size >= 1 && size <= 8);
    last = {false, controller, address, 0, {}, size, timeout};
    ++transfers;
    const auto result = nextResult;
    nextResult = Result::Success;
    if (result == Result::Nack || result == Result::Error)
        return ESP_FAIL;
    if (result == Result::Timeout) {
        data[0] = 0xFF;
        return ESP_ERR_TIMEOUT;
    }
    if (result == Result::NoReadCount)
        return ESP_OK;
    if (result == Result::ZeroRead) {
        *readCount = 0;
        return ESP_OK;
    }
    const size_t completed = result == Result::ShortRead ? size - 1 : size;
    std::memcpy(data, buses[controller].replies[address], completed);
    *readCount = completed;
    return result == Result::ErrorAfterRead ? ESP_FAIL : ESP_OK;
}
esp_err_t i2cWriteReadNonStop(uint8_t controller, uint16_t address,
                              const uint8_t *writeData, size_t writeSize,
                              uint8_t *readData, size_t readSize,
                              uint32_t timeout, size_t *readCount)
{
    checkHeld(controller);
    assert(buses[controller].running && address >= 0x08 && address <= 0x77);
    assert(writeData && writeSize == 1 && readData && readCount && readSize >= 1 && readSize <= 7);
    last = {true, controller, address, writeSize, {*writeData}, readSize, timeout};
    ++transfers;
    const auto result = nextResult;
    nextResult = Result::Success;
    if (result == Result::Nack)
        return ESP_FAIL; // HAL may return without touching readCount.
    if (result == Result::Timeout) {
        readData[0] = 0xFF; // Partial transfer may have touched the destination.
        return ESP_ERR_TIMEOUT;
    }
    const size_t completed = result == Result::ShortRead ? readSize - 1 : readSize;
    for (size_t i = 0; i < completed; ++i)
        readData[i] = buses[controller].registers[address][static_cast<uint8_t>(*writeData + i)];
    *readCount = completed;
    return result == Result::ErrorAfterRead ? ESP_FAIL : ESP_OK;
}

peripheral_bus_type_t perimanGetPinBusType(uint8_t pin)
{
    assert(pin < 40);
    return pins[pin].type;
}
int8_t perimanGetPinBusNum(uint8_t pin)
{
    assert(pin < 40);
    return pins[pin].controller;
}

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    assert(mutexCreates < TEST_CONTROLLERS);
    mutexes[mutexCreates++] = storage;
    return storage;
}
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t wait)
{
    assert(mutex);
    lastWait = wait;
    if (mutex->holder)
        return pdFALSE;
    mutex->holder = task;
    ++takes;
    return pdTRUE;
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex)
{
    assert(mutex && mutex->holder == task);
    mutex->holder = nullptr;
    ++gives;
    return pdTRUE;
}
TaskHandle_t xSemaphoreGetMutexHolder(SemaphoreHandle_t mutex)
{
    assert(mutex);
    return mutex->holder;
}
TaskHandle_t xTaskGetCurrentTaskHandle() { return task; }
uint32_t millis() { return 0; }

int main()
{
    preflight();
    registers();
    readFailures();
    vendorAndAddressIsolation();
    for (int controller = 0; controller < TEST_CONTROLLERS; ++controller)
        commandStops(controller);
    readinessLoss();
    powerAdmission();
    assert(takes == gives);
}
