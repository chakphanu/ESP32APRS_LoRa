// INA219 and PZEM-004T without the hardware: what the driver, the library and the core
// make of the registers and of the frames that the data sheets describe.
#include <Arduino.h>
#include <Wire.h>
#include <ModbusMaster.h>
#include "bus/i2c_device.h"
#include "bus/uart.h"
#include "devices.h"
#include "i2c/ina219.h"
#include "i2c/bme280.h"
#include "i2c/ccs811.h"
#include "modbus.h"
#include "sensors/lifecycle.h"
#include <cstdio>
#include <initializer_list>
#include <vector>

using namespace fw::sensor;
using Bytes = std::vector<uint8_t>;

extern ModbusMaster modbus;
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

void testBme280()
{
    const auto device = fw::bus::I2cDevice::approved(0, 0x76);
    const auto &driver = bme280::driver;
    void *node = nullptr;
    const auto start = [&] {
        const fw::bus::I2cVendorLease lease(device, 0);
        if (!node)
            node = driver.create(lease);
        assert(node);
        return driver.begin(node, lease);
    };

    Wire.regs[0xd0] = 0x60;
    Wire.nack = 0xf3;
    assert(!start() && !Wire.held && Wire.polls == 0);
    Wire.nack = -1;
    Wire.shortRead = 0xf3;
    assert(!start() && !Wire.held && Wire.polls == 1);
    Wire.shortRead = -1;
    Wire.polls = 0;
    Wire.busy = 100;
    nowMs = UINT32_MAX - 50;
    const uint32_t before = nowMs;
    assert(!start() && !Wire.held && Wire.polls > 1 && Wire.polls <= 10);
    assert(nowMs - before <= 120);
    Wire.busy = 0;
    for (int reg : {0x88, 0xe1}) {
        Wire.shortRead = reg;
        assert(!start() && !Wire.held);
    }
    Wire.shortRead = -1;
    Wire.nack = 0xf5;
    assert(!start() && !Wire.held);
    Wire.nack = -1;
    Wire.polls = 0;
    Wire.busy = 2;
    // Bosch compensation example for temperature and pressure.
    const uint8_t coefficients[] = {
        0x70, 0x6b, 0x43, 0x67, 0x18, 0xfc, 0x7d, 0x8e, 0x43, 0xd6, 0xd0, 0x0b,
        0x27, 0x0b, 0x8c, 0x00, 0xf9, 0xff, 0x8c, 0x3c, 0xf8, 0xc6, 0x70, 0x17
    };
    std::memcpy(Wire.regs + 0x88, coefficients, sizeof(coefficients));
    Wire.regs[0xe2] = 1; // H2 = 256
    Wire.regs[0xe4] = 0xff;
    Wire.regs[0xe5] = 0x0f; // H4 = -1, H5 = 0
    // adc_P = 415148, adc_T = 519888, adc_H = 12736 (50 percent).
    const uint8_t frame[] = {0x65, 0x5a, 0xc0, 0x7e, 0xed, 0, 0x31, 0xc0};
    std::memcpy(Wire.regs + 0xf7, frame, sizeof(frame));
    assert(start() && !Wire.held && Wire.polls == 3);
    assert(Wire.regs[0xf4] == 0xb7 && Wire.regs[0xf2] == 5);
    Fixture fixture(PORT_BME280_I2C0, 0x76, {SENSOR_TEMPERATURE, SENSOR_PRESSURE, SENSOR_HUMIDITY});
    const auto read = [&] {
        return fixture.read([&](const Reading &reading) {
            const fw::bus::I2cVendorLease lease(device, 0);
            return driver.read(reading, node, 0, lease) == ReadOutcome::Succeeded;
        });
    };
    Wire.measuring = 2;
    assert(read() && !Wire.held && Wire.bmeBursts == 1 && Wire.measuring == 0);
    fixture.expect({25.08, 1006.5325, 50});
    assert(Wire.regs[0xf4] == 0x4c && Wire.regs[0xf2] == 2 && Wire.regs[0xf5] == 0x10);
    const SensorData previous[] = {fixture.rows[0], fixture.rows[1], fixture.rows[2]};
    const auto rejected = [&] {
        assert(!read() && !Wire.held);
        for (int i = 0; i < 3; ++i) {
            const auto &row = fixture.rows[i];
            assert(row.timeSample == previous[i].timeSample && row.sample == previous[i].sample);
            assert(row.counter == previous[i].counter && row.sum == previous[i].sum &&
                   row.timeAvg == previous[i].timeAvg && row.average == previous[i].average);
        }
    };
    Wire.nackForced = true;
    rejected();
    Wire.nackForced = false;
    for (int reg : {0xf4, 0xf2, 0xf5, 0xf3, 0xf7}) {
        Wire.nack = reg;
        rejected();
    }
    Wire.nack = -1;
    for (int reg : {0xf3, 0xf4, 0xf7}) {
        Wire.shortRead = reg;
        rejected();
    }
    Wire.shortRead = -1;
    Wire.measuring = 200;
    rejected();
    assert(Wire.measuring > 0 && Wire.bmeBursts == 2);
    Wire.measuring = 0;
    Wire.regs[0xfd] = 0x32;
    assert(read() && !Wire.held && Wire.bmeBursts == 3);
    fixture.expect({25.08, 1006.5325, 51});
    driver.destroy(node);
    Wire = {};
}

void testCcs811()
{
    const auto device = fw::bus::I2cDevice::approved(0, 0x5a);
    const auto &driver = ccs811::driver;
    void *node;
    Wire.regs[0x20] = 0x81;
    Wire.regs[0x24] = 0x20;
    Wire.regs[0] = 0x98; // A separate STATUS read would still report ready.
    {
        const fw::bus::I2cVendorLease lease(device, 0);
        node = driver.create(lease);
        Wire.nackDrive = true;
        assert(node && !driver.begin(node, lease) && Wire.regs[1] == 0);
        Wire.nackDrive = false;
        Wire.shortRead = 1;
        assert(!driver.begin(node, lease) && Wire.regs[1] == 0x10);
        Wire.shortRead = -1;
        assert(driver.begin(node, lease) && Wire.regs[1] == 0x10);
    }
    int statusReads = Wire.statusReads;
    Fixture fixture(PORT_CCS811_I2C0, 0x5a, {SENSOR_CO2, SENSOR_TVOC});
    const auto check = [&](ReadOutcome expected) {
        assert(fixture.read([&](const Reading &reading) {
            const fw::bus::I2cVendorLease lease(device, 0);
            const auto result = driver.read(reading, node, 0, lease);
            assert(result == expected);
            return result == ReadOutcome::Succeeded;
        }) == (expected == ReadOutcome::Succeeded));
        assert(!Wire.held && Wire.statusReads == statusReads);
    };
    Wire.regs[2] = 2;
    Wire.regs[4] = 1;
    Wire.regs[5] = 2;
    Wire.regs[6] = 0x98;
    check(ReadOutcome::Succeeded);
    fixture.expect({512, 1161});
    const SensorData previous[] = {fixture.rows[0], fixture.rows[1]};
    Wire.regs[6] = 0x90; // No fresh sample, same payload.
    check(ReadOutcome::NotReady);
    Wire.regs[6] = 0x98;
    Wire.regs[3] = 1;
    Wire.shortRead = 2;
    check(ReadOutcome::Failed);
    Wire.shortRead = -1;
    Wire.nack = 2;
    check(ReadOutcome::Failed);
    Wire.nack = -1;
    Wire.regs[6] = 0x99; // DATA_READY and ERROR together.
    check(ReadOutcome::Restart);
    for (int i = 0; i < 2; ++i) {
        const auto &row = fixture.rows[i];
        assert(row.timeSample == previous[i].timeSample && row.sample == previous[i].sample);
        assert(row.timeAvg == previous[i].timeAvg && row.counter == previous[i].counter &&
               row.sum == previous[i].sum);
    }
    Wire.regs[6] = 0x98;
    check(ReadOutcome::Succeeded);
    assert(Wire.bursts == 5);
    fixture.expect({513, 1161});
    Wire.regs[0x24] = 0x11;
    {
        const fw::bus::I2cVendorLease lease(device, 0);
        assert(driver.begin(node, lease));
    }
    Wire.regs[0] = Wire.regs[6] = 0x90;
    statusReads = Wire.statusReads + 1;
    check(ReadOutcome::NotReady);
    assert(Wire.bursts == 5);
    Wire.regs[0] = 0x98;
    ++statusReads;
    check(ReadOutcome::Succeeded);
    assert(Wire.bursts == 6);
    driver.destroy(node);
    Wire = {};
}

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
    assert(!fixture.rows[1].atLimit);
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
    assert(!fixture.rows[0].atLimit && fixture.rows[1].atLimit && fixture.rows[2].atLimit); // The current can be larger.
    chip.shunt = -32000;
    assert(read());
    fixture.expect({20, -3.2, -64});
    assert(fixture.rows[1].atLimit);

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

    // A bad exception must neither change the register bank nor expose the
    // preceding meter's values, even when the zero exception has a valid CRC.
    for (const uint8_t code : {0, 1, 2})
    {
        static Bytes invalid;
        const uint8_t slave = 0x40 + code;
        invalid = frame({slave, 0x84, code});
        if (code)
            invalid.back() ^= 1;
        Fixture meter(PORT_PZEM, slave, {SENSOR_VOLTAGE, SENSOR_CURRENT});
        line.requests.clear();
        line.answer = [](const Bytes &request) {
            return request[1] == 0x04 ? invalid : reply(request[0], 0x03);
        };
        assert(!meter.read(readModbusSensor));
        assert(!meter.rows[0].visable && !meter.rows[1].visable);
        assert((line.requests == std::vector<Bytes>{request(slave, 0x04), request(slave, 0x04)}));

        line.requests.clear();
        line.answer = [](const Bytes &request) { return reply(request[0], request[1]); };
        assert(meter.read(readModbusSensor));
        assert(line.requests == std::vector<Bytes>{request(slave, 0x04)});
        meter.expect({230.5, 70.0});
    }

    // Continuous input during either drain must not block the sensor worker
    // or permit sending on a busy line. The next clean read still works.
    {
        Fixture meter(PORT_PZEM, 0x45, {SENSOR_VOLTAGE});
        line.requests.clear();
        line.received.assign(1024, 0xaa);
        const uint32_t start = nowMs;
        assert(!meter.read(readModbusSensor));
        assert(line.requests.empty() && !line.received.empty() && !meter.rows[0].visable);
        assert(nowMs - start - 31000 < 110);
        line.received.clear();
        line.answer = [](const Bytes &request) {
            Bytes bytes = frame({request[0], 0x84, 1});
            bytes.resize(1024, 0xbb);
            return bytes;
        };
        assert(!meter.read(readModbusSensor));
        assert(line.requests.size() == 1 && !line.received.empty());
        line.received.clear();
        line.answer = [](const Bytes &request) { return reply(request[0], request[1]); };
        assert(meter.read(readModbusSensor));
        assert(line.requests.size() == 2 && line.requests.back() == request(0x45, 0x04));
        meter.expect({230.5});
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

// Answers of real meters, as their users published them, with what the display or the log of
// the other software showed for them. Those programs ask for ten registers and we ask for
// nine, so the test makes the answer with nine of them itself: the same registers without
// the last one, the alarm, and a new checksum. No answer with nine was ever recorded.
void testRealFrames()
{
    static Bytes answer;
    line.answer = [](const Bytes &) { return answer; };
    const auto check = [&](const Bytes &original, std::initializer_list<double> values) {
        assert(original.size() == 25 && frame(Bytes(original.begin(), original.end() - 2)) == original);
        Fixture fixture(PORT_PZEM, original[0], {SENSOR_VOLTAGE, SENSOR_CURRENT, SENSOR_POWER, SENSOR_ENERGY, SENSOR_FREQ, SENSOR_PF});
        answer = original; // Not what we asked for.
        assert(!fixture.read(readModbusSensor) && !fixture.rows[0].visable);
        Bytes nine(original.begin(), original.begin() + 21);
        nine[2] = 18;
        answer = frame(nine);
        assert(fixture.read(readModbusSensor));
        fixture.expect(values);
    };
    // Display: 224.40 V 0.108 A 24.10 W 50.0 Hz 0.99.
    check({0x01, 0x04, 0x14, 0x08, 0xc4, 0x00, 0x6c, 0x00, 0x00, 0x00, 0xf1, 0x00, 0x00,
           0x18, 0x3d, 0x00, 0x00, 0x01, 0xf4, 0x00, 0x63, 0x00, 0x00, 0xda, 0x70},
          {224.4, 0.108, 24.1, 6205, 50, 0.99});
    // Display: 123 V 90.882 A 3874 W 60 Hz 0.35. The high words are in use.
    check({0x01, 0x04, 0x14, 0x04, 0xd1, 0x63, 0x02, 0x00, 0x01, 0x97, 0x53, 0x00, 0x00,
           0x1d, 0x93, 0x00, 0x02, 0x02, 0x57, 0x00, 0x23, 0x00, 0x00, 0xf2, 0x68},
          {123.3, 90.882, 3873.9, 138643, 59.9, 0.35});
    // Display: 123 V 90.811 A 3813 W 0.34.
    check({0x01, 0x04, 0x14, 0x04, 0xd1, 0x62, 0xbb, 0x00, 0x01, 0x94, 0xef, 0x00, 0x00,
           0x1d, 0xbb, 0x00, 0x02, 0x02, 0x58, 0x00, 0x22, 0x00, 0x00, 0x57, 0x1f},
          {123.3, 90.811, 3812.7, 138683, 60, 0.34});
    // Display: 218 V 2.127 A 453 W 0.98.
    check({0x01, 0x04, 0x14, 0x08, 0x7f, 0x08, 0x4f, 0x00, 0x00, 0x11, 0xaf, 0x00, 0x00,
           0x1c, 0xa2, 0x00, 0x02, 0x01, 0xf6, 0x00, 0x62, 0x00, 0x00, 0x11, 0xfb},
          {217.5, 2.127, 452.7, 138402, 50.2, 0.98});
    // Log: 232.4 V 1.468 A 269.5 W 5420 Wh 50.0 Hz 0.79.
    check({0x02, 0x04, 0x14, 0x09, 0x14, 0x05, 0xbc, 0x00, 0x00, 0x0a, 0x87, 0x00, 0x00,
           0x15, 0x2c, 0x00, 0x00, 0x01, 0xf4, 0x00, 0x4f, 0x00, 0x00, 0x2a, 0x3d},
          {232.4, 1.468, 269.5, 5420, 50, 0.79});
    // Log: 238.6 V 2.388 A 499.3 W 7492378 Wh 50.0 Hz 0.88.
    check({0x0a, 0x04, 0x14, 0x09, 0x52, 0x09, 0x54, 0x00, 0x00, 0x13, 0x81, 0x00, 0x00,
           0x53, 0x1a, 0x00, 0x72, 0x01, 0xf4, 0x00, 0x58, 0x00, 0x00, 0xb3, 0xcd},
          {238.6, 2.388, 499.3, 7492378, 50, 0.88});
    // Log: 237.8 V 0.625 A 130.5 W 7624749 Wh 50.0 Hz 0.88.
    check({0x0b, 0x04, 0x14, 0x09, 0x4a, 0x02, 0x71, 0x00, 0x00, 0x05, 0x19, 0x00, 0x00,
           0x58, 0x2d, 0x00, 0x74, 0x01, 0xf4, 0x00, 0x58, 0x00, 0x00, 0x8c, 0x55},
          {237.8, 0.625, 130.5, 7624749, 50, 0.88});

    // Refused. The first one is from a real meter too, damaged on the way: its frequency
    // would be 24.4 Hz.
    const Bytes damaged{0x01, 0x04, 0x14, 0x08, 0x32, 0x08, 0xe5, 0x00, 0x00, 0x12, 0xec, 0x00, 0x00,
                        0x52, 0x08, 0x00, 0x01, 0x00, 0xf4, 0x00, 0x5a, 0x00, 0x00, 0x92, 0xd3};
    assert(frame(Bytes(damaged.begin(), damaged.end() - 2)) != damaged);
    Bytes nine(damaged.begin(), damaged.begin() + 21);
    nine[2] = 18;
    nine.insert(nine.end(), damaged.end() - 2, damaged.end());
    // The refusal of a meter that does not know the registers, as recorded. It answers 0x03,
    // so the same for 0x04 is made here.
    const Bytes refusal{0x01, 0x83, 0x02, 0xc0, 0xf1};
    assert(frame({0x01, 0x83, 0x02}) == refusal);
    for (const Bytes &bad : {damaged, nine, refusal, frame({0x01, 0x84, 0x02})})
    {
        Fixture fixture(PORT_PZEM, 0x01, {SENSOR_VOLTAGE, SENSOR_FREQ});
        answer = bad;
        assert(!fixture.read(readModbusSensor) && !fixture.rows[0].visable && !fixture.rows[1].visable);
    }
}

} // namespace

namespace fw::bus {
ModbusLease::ModbusLease(const settings::SerialSettings &, int) : stream_(&line) {}
ModbusLease::~ModbusLease() = default;
void ModbusLease::setTransmit(bool) { std::abort(); }

I2cLease::I2cLease(int, uint32_t) { assert(!Wire.held); Wire.held = true; }
I2cLease::I2cLease(int, uint32_t, Access) {}
I2cLease::I2cLease(int, uint32_t, bool, int, int) {}
I2cLease::~I2cLease() { Wire.held = false; }
TwoWire *I2cLease::wire() const { return &Wire; }
uint32_t I2cLease::generation() const { return 1; }
} // namespace fw::bus

Stream &Serial = line; // Only for the parts of the libraries that print.

int main()
{
    testBme280();
    testCcs811();
    testIna219();
    testPzem();
    testRealFrames();
    std::puts("Registers of the data sheets passed");
}
