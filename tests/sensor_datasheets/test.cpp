// INA219 and PZEM-004T without the hardware: what the driver, the library and the core
// make of the registers and of the frames that the data sheets describe.
#include <Arduino.h>
#include <Wire.h>
#include <ModbusMaster.h>
#include "bus/uart.h"
#include "i2c/ina219.h"
#include "modbus.h"
#include "sensors/lifecycle.h"
#include <cstdio>
#include <initializer_list>
#include <vector>

using namespace fw::sensor;
using Bytes = std::vector<uint8_t>;

ModbusMaster modbus;
static bool parkWanted = false;
bool fw::sensor::parkRequested() { return parkWanted; }

namespace {

uint16_t crc(const Bytes &bytes)
{
    uint16_t sum = 0xffff;
    for (const uint8_t byte : bytes)
    {
        sum ^= byte;
        for (int bit = 0; bit < 8; ++bit)
            sum = sum & 1 ? sum >> 1 ^ 0xa001 : sum >> 1;
    }
    return sum;
}

Bytes frame(Bytes bytes)
{
    const uint16_t sum = crc(bytes);
    bytes.push_back(sum & 0xff); // The low byte goes first.
    bytes.push_back(sum >> 8);
    return bytes;
}

// The line to a module. It answers when a request is complete.
struct Line : Stream {
    Bytes (*answer)(const Bytes &request) = nullptr;
    std::vector<Bytes> requests;
    Bytes sent, received;

    int available() override { return int(received.size()); }
    int read() override
    {
        if (received.empty())
            return -1;
        const int byte = received.front();
        received.erase(received.begin());
        return byte;
    }
    int peek() override { return received.empty() ? -1 : received.front(); }
    size_t write(uint8_t byte) override { sent.push_back(byte); return 1; }
    void flush() override
    {
        requests.push_back(sent);
        received = answer(sent);
        sent.clear();
    }
} line;

struct Fixture {
    SensorData rows[SENSOR_NUMBER]{};
    SensorInputs inputs{};
    SensorCore core{rows};
    uint16_t enabled = 0;

    Fixture(uint8_t port, uint16_t address, std::initializer_list<uint16_t> types)
    {
        int row = 0;
        for (const uint16_t type : types)
        {
            auto &entry = inputs.sensor[row];
            entry.enable = true;
            entry.port = port;
            entry.type = type;
            entry.address = address;
            entry.samplerate = 5;
            entry.averagerate = 60;
            entry.eqns[1] = 1;
            enabled |= 1u << row++;
        }
        inputs.modbus_de_gpio = -1;
        assert(core.start(nowMs) && core.fixedSetupComplete(nowMs));
        assert(core.acceptInputs(enabled, true, false, enabled, 0, nowMs) == InputsOutcome::BeginInit);
        for (row = 0; row < SENSOR_NUMBER; ++row)
        {
            Ticket ticket;
            if (core.needsInit(row))
                assert(core.issueInit(row, nowMs, ticket) && core.finishInit(ticket, InitOutcome::Attempted, nowMs));
        }
        assert(core.completeInit(nowMs));
    }

    template <class Read>
    bool read(Read driver)
    {
        nowMs += 31000;
        Ticket ticket;
        assert(core.issueRead(0, nowMs, enabled, nowMs, ticket));
        const Reading reading(inputs, core, ticket);
        const bool success = driver(reading);
        assert(core.finishRead(ticket, 5, success, nowMs));
        return success;
    }

    void expect(std::initializer_list<double> values) const
    {
        int row = 0;
        for (const double value : values)
        {
            if (!rows[row].visable || std::fabs(rows[row].sample - value) > 1e-6 * std::fmax(1, std::fabs(value)))
            {
                std::fprintf(stderr, "row %d: %.9g, expected %.9g\n", row, rows[row].sample, value);
                std::abort();
            }
            ++row;
        }
    }
};

// Current_LSB = 0.04096 / (calibration * shunt), and one step of power is 20 of current.
void testIna219()
{
    Fixture fixture(PORT_INA219_I2C0, 0x40, {SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_POWER});
    Ina219Driver driver;
    const auto read = [&] {
        return fixture.read([&](const Reading &reading) {
            const fw::bus::I2cVendorLease lease(fw::bus::I2cDevice::approved(0, 0x40), 0);
            return driver.read(reading, lease);
        });
    };
    auto &chip = Wire.chip;
    // The example of the data sheet: 20 mV at the shunt and 11.98 V. Its shunt has
    // 2 mOhm and carries 10 A. That of the usual module has 100 mOhm, so it is 0.2 A.
    chip.shunt = 0x07d0;
    chip.bus = 0x5d98 >> 3;
    assert(read());
    assert(chip.calibration == 4096); // 0.1 mA and 2 mW a step.
    // 32 V, 320 mV, 12 bits, shunt and bus without a pause.
    assert(chip.config == 0x399f);
    assert(chip.reg(4) == 2000 && chip.reg(3) == 1198);
    fixture.expect({11.98, 0.2, 2.396});

    // The other direction. The power register has no sign, the row has.
    chip.shunt = -2000;
    assert(chip.reg(1) == 0xf830 && chip.reg(3) == 1198 && read());
    fixture.expect({11.98, -0.2, -2.396});
    chip.shunt = -10000;
    chip.bus = 3000;
    assert(read());
    fixture.expect({12, -1, -12});

    // Above 65.5 W the power register needs all its 16 bits.
    chip.shunt = 30000;
    chip.bus = 6000;
    assert(chip.reg(3) == 36000 && read());
    fixture.expect({24, 3, 72});
    chip.bus = 6250;
    chip.shunt = 32000;
    assert(read());
    fixture.expect({25, 3.2, 80});

    chip.shunt = 1; // One step.
    chip.bus = 1;
    assert(read());
    fixture.expect({0.004, 0.0001, 4e-7});

    chip.shunt = 32000; // The whole range of 320 mV.
    chip.bus = 5000;
    assert(read());
    fixture.expect({20, 3.2, 64});
    chip.shunt = -32000;
    assert(read());
    fixture.expect({20, -3.2, -64});

    // A chip that lost its supply has no calibration and no reading for about a millisecond.
    // It must not give 0 V and 0 A.
    chip = {};
    chip.notReady = 2;
    chip.shunt = 2000;
    chip.bus = 0x5d98 >> 3;
    assert(read());
    fixture.expect({11.98, 0.2, 2.396});

    // It never gets ready: no value this time.
    chip.notReady = 1000;
    assert(!read());
    fixture.expect({11.98, 0.2, 2.396});
    chip.notReady = 0;
    assert(read());

    Wire.present = false;
    chip.shunt = 100;
    assert(!read());
    fixture.expect({11.98, 0.2, 2.396});
}

// 230.5 V, 70.000 A, 16135.0 W, 123456 Wh, 50.0 Hz, 0.95. The low word goes first.
const Bytes measurements = {0x09, 0x01, 0x11, 0x70, 0x00, 0x01, 0x76, 0x46, 0x00, 0x02,
                            0xe2, 0x40, 0x00, 0x01, 0x01, 0xf4, 0x00, 0x5f};

Bytes reply(uint8_t slave, uint8_t function)
{
    Bytes bytes = {slave, function, uint8_t(measurements.size())};
    bytes.insert(bytes.end(), measurements.begin(), measurements.end());
    return frame(bytes);
}

void testPzem()
{
    // A request for all ten registers that is known from the use of the module.
    assert(frame({0xf8, 0x04, 0x00, 0x00, 0x00, 0x0a}) == (Bytes{0xf8, 0x04, 0x00, 0x00, 0x00, 0x0a, 0x64, 0x64}));
    const auto request = [](uint8_t slave, uint8_t function) { return frame({slave, function, 0, 0, 0, 9}); };
    const auto all = {230.5, 70.0, 16135.0, 123456.0, 50.0, 0.95};

    for (const uint8_t slave : {0x01, 0xf7, 0xf8})
    {
        Fixture fixture(PORT_PZEM, slave, {SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_POWER, SENSOR_ENERGY, SENSOR_FREQ, SENSOR_PF});
        line.requests.clear();
        line.answer = [](const Bytes &request) { return reply(request[0], request[1]); };
        assert(fixture.read(readModbusSensor));
        fixture.expect(all);
        assert(line.requests == std::vector<Bytes>{request(slave, 0x04)});
    }

    // A module that refuses 0x04, with the error frame of the data sheet.
    for (const uint8_t code : {1, 2})
    {
        static uint8_t refusal;
        refusal = code;
        const uint8_t slave = 0x20 + code;
        Fixture fixture(PORT_PZEM, slave, {SENSOR_VOLTAGE, SENSOR_CURRENT});
        line.requests.clear();
        line.answer = [](const Bytes &request) {
            return request[1] == 0x04 ? frame({request[0], 0x84, refusal}) : reply(request[0], 0x03);
        };
        assert(fixture.read(readModbusSensor));
        fixture.expect({230.5, 70.0});
        assert((line.requests == std::vector<Bytes>{request(slave, 0x04), request(slave, 0x03)}));
    }

    // One wrong bit anywhere in the answer, or an answer that ends early: no value.
    static Bytes damaged;
    Fixture fixture(PORT_PZEM, 0x01, {SENSOR_VOLTAGE, SENSOR_CURRENT});
    line.answer = [](const Bytes &) { return damaged; };
    const Bytes good = reply(0x01, 0x04);
    for (size_t bit = 0; bit < good.size() * 8; ++bit)
    {
        damaged = good;
        damaged[bit / 8] ^= 1u << bit % 8;
        assert(!fixture.read(readModbusSensor) && !fixture.rows[0].visable && !fixture.rows[1].visable);
    }
    for (size_t size = 0; size < good.size(); ++size)
    {
        damaged = Bytes(good.begin(), good.begin() + size);
        assert(!fixture.read(readModbusSensor) && !fixture.rows[0].visable);
    }
    damaged = good;
    assert(fixture.read(readModbusSensor));
    fixture.expect({230.5, 70.0});

    // A meter often answers the second request when the first one got lost or came back damaged.
    static unsigned fails;
    line.answer = [](const Bytes &) {
        if (!fails)
            return reply(0x01, 0x04);
        --fails;
        return damaged;
    };
    Bytes broken = good;
    broken[4] ^= 1;
    for (const Bytes &bad : {Bytes{}, Bytes(good.begin(), good.begin() + 7), broken})
    {
        Fixture repeated(PORT_PZEM, 0x01, {SENSOR_VOLTAGE, SENSOR_CURRENT});
        damaged = bad;
        fails = 1;
        line.requests.clear();
        assert(repeated.read(readModbusSensor) && line.requests.size() == 2);
        repeated.expect({230.5, 70.0});

        // One repeat, and with it less time than the 2 s that one request took before.
        fails = 9;
        line.requests.clear();
        uint32_t start = nowMs;
        assert(!repeated.read(readModbusSensor) && line.requests.size() == 2);
        assert(nowMs - start - 31000 < 1200);

        // Nobody waits for the repeat when the worker has to park.
        parkWanted = true;
        line.requests.clear();
        start = nowMs;
        assert(!repeated.read(readModbusSensor) && line.requests.size() == 1);
        assert(nowMs - start - 31000 < 600);
        parkWanted = false;
    }
    // Lost, then refused, then lost again: the repeat is there once for the whole read.
    {
        Fixture refusing(PORT_PZEM, 0x30, {SENSOR_VOLTAGE});
        line.requests.clear();
        line.answer = [](const Bytes &request) {
            return line.requests.size() == 2 ? frame({request[0], 0x84, 1}) : Bytes{};
        };
        const uint32_t start = nowMs;
        assert(!refusing.read(readModbusSensor) && line.requests.size() == 3);
        assert(nowMs - start - 31000 < 2000);
    }
    // Other modules may be slower. They keep their time and get no second request.
    {
        Fixture slow(PORT_MODBUS_16, 1000, {SENSOR_VOLTAGE});
        line.requests.clear();
        line.answer = [](const Bytes &) { return Bytes{}; };
        const uint32_t start = nowMs;
        assert(!slow.read(readModbusSensor) && line.requests.size() == 1);
        assert(nowMs - start - 31000 > 1900);
    }
    line.answer = [](const Bytes &) { return damaged; };

    // Right in itself, but not the nine registers that were asked for. The first one is
    // from a meter for direct current, which has eight and in another order.
    for (const Bytes &other : {Bytes{0x01, 0x04, 0x10, 0x05, 0x40, 0x00, 0x0a, 0x00, 0x0d, 0x00, 0x00,
                                     0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xd6, 0x29},
                               frame({0x01, 0x04, 0x02, 0x08, 0x98}), frame({0x01, 0x04, 0x00})})
    {
        assert(frame(Bytes(other.begin(), other.end() - 2)) == other);
        Fixture refused(PORT_PZEM, 0x01, {SENSOR_VOLTAGE, SENSOR_CURRENT});
        damaged = other;
        assert(!refused.read(readModbusSensor) && !refused.rows[0].visable && !refused.rows[1].visable);
    }
}

} // namespace

namespace fw::bus {
ModbusLease::ModbusLease(const settings::SerialSettings &, int) : stream_(&line) {}
ModbusLease::~ModbusLease() = default;
void ModbusLease::setTransmit(bool) { std::abort(); }

I2cLease::I2cLease(int, uint32_t) {}
I2cLease::I2cLease(int, uint32_t, Access) {}
I2cLease::I2cLease(int, uint32_t, bool, int, int) {}
I2cLease::~I2cLease() = default;
TwoWire *I2cLease::wire() const { return &Wire; }
uint32_t I2cLease::generation() const { return 1; }
} // namespace fw::bus

Stream &Serial = line; // Only for the parts of the libraries that print.

int main()
{
    testIna219();
    testPzem();
    std::puts("Registers of the data sheets passed");
}
