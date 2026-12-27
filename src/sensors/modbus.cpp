/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "devices.h"
#include "sensor_drivers.h"
#include "bus/uart.h"
#include "sensors/lifecycle.h"
#include <Arduino.h>
#include <ModbusMaster.h>
#include <bitset>

ModbusMaster modbus; // Only the sensor worker, and the boot before it.

namespace fw::sensor::registers {

// The plain registers, of 16 bits on the first port and of 32 on the second.
const ModbusDriver driver = {
    [](unsigned index, uint16_t address) {
        return ModbusQuery{uint16_t(address / 1000), uint16_t(address % 1000),
                           uint16_t(index ? 2 : 1)};
    },
    [](unsigned index, uint16_t) {
        return index ? ModbusMeasurement{0, 1} : ModbusMeasurement{0};
    },
};

} // namespace fw::sensor::registers

namespace {

using fw::sensor::ModbusFunction;
using fw::sensor::ModbusQuery;

// Between ModbusMaster and the port. The library takes an answer of any length and leaves
// the registers that did not come as they were, so an answer goes to it only when it has
// the number of bytes that was asked for. It also ends a wait before the library does.
class AnswerFilter : public Stream
{
public:
    void open(Stream &port) { port_ = &port; }

    bool expect(const ModbusQuery &query, ModbusFunction function)
    {
        slave_ = query.slave;
        function_ = static_cast<uint8_t>(function);
        dataBytes_ = 2 * query.count;
        waitMs_ = query.waitMs;
        sent_ = false;
        return discardPending();
    }

    int available() override
    {
        if (!ready_)
            collect();
        return ready_ ? size_ - next_ : 0;
    }

    int read() override
    {
        if (!sent_)
            return -1; // expect() already performed the bounded pre-transmit drain.
        return available() ? frame_[next_++] : -1;
    }

    int peek() override { return port_->peek(); }
    size_t write(uint8_t byte) override { return port_->write(byte); }

    // The library calls this once, when the request is complete.
    void flush() override
    {
        port_->flush();
        sentAt_ = millis();
        sent_ = true;
        ready_ = false;
        size_ = next_ = 0;
    }

    // Between two requests. The rest of a refused answer may still be on its way, and 5 ms
    // are more than the 3.5 characters between two frames at 9600 baud.
    bool waitForSilence()
    {
        const uint32_t start = millis();
        unsigned silentMs = 0;
        for (unsigned attempt = 0; attempt < 100; ++attempt)
        {
            if (fw::sensor::parkRequested() || uint32_t(millis() - start) >= 100)
                return false;
            delay(1);
            if (port_->available() > 0)
            {
                if (!discardPending())
                    return false;
                silentMs = 0;
            }
            else if (++silentMs == 5)
                return true;
        }
        return false;
    }

private:
    // At most one maximum RTU frame per drain. A continuously readable
    // UART must not keep the worker inside ModbusMaster's flush loop.
    bool discardPending()
    {
        for (unsigned left = 256; left; --left)
            if (port_->read() < 0)
                return true;
        return port_->available() == 0;
    }

    static constexpr uint8_t shortest = 5; // An exception. The library checks the start of a frame here.

    void collect()
    {
        while (!ready_ && port_->available())
        {
            frame_[size_++] = port_->read();
            if (size_ < shortest)
                continue;
            if (frame_[0] == slave_ && frame_[1] == (function_ | 0x80))
            {
                // ModbusMaster returns a nonzero exception before checking its CRC.
                // Code zero would report success without loading any registers.
                uint16_t crc = 0xffff;
                for (uint8_t i = 0; i < shortest; ++i)
                    crc = crc16_update(crc, frame_[i]);
                if (crc != 0 || frame_[2] == 0)
                    refuse(ModbusMaster::ku8MBInvalidCRC);
                else
                    ready_ = true;
            }
            else if (frame_[0] != slave_ || frame_[1] != function_)
                ready_ = true; // The library rejects a different slave or function.
            else if (frame_[2] != dataBytes_ || shortest + dataBytes_ > sizeof(frame_))
                refuse(ModbusMaster::ku8MBInvalidCRC);
            else
                ready_ = size_ == shortest + dataBytes_;
        }
        if (!ready_ && uint32_t(millis() - sentAt_) >= waitMs_)
            refuse(ModbusMaster::ku8MBResponseTimedOut);
    }

    // The library ends a request with the code of an exception, whatever the code is.
    void refuse(uint8_t result)
    {
        frame_[0] = slave_;
        frame_[1] = function_ | 0x80;
        frame_[2] = result;
        size_ = shortest;
        ready_ = true;
    }

    Stream *port_ = nullptr;
    uint32_t sentAt_ = 0;
    uint16_t waitMs_ = 0;
    uint8_t frame_[shortest + 2 * 16];
    uint8_t slave_ = 0, function_ = 0, dataBytes_ = 0;
    uint8_t size_ = 0, next_ = 0;
    bool sent_ = false, ready_ = false;
};

AnswerFilter answerFilter; // There is one Modbus line.

// ModbusMaster invokes callbacks synchronously on the task that owns the
// transaction. Keep the lease and the callbacks alive until result copying
// has completed. A rejected nested lease must leave the current master alone.
class ModbusTransaction
{
public:
    ModbusTransaction(const SensorInputs &inputs, uint8_t slave)
        : lease_(inputs.serial, inputs.modbus_de_gpio)
    {
        if (!lease_)
            return;
        answerFilter.open(*lease_.stream());
        modbus.begin(slave, answerFilter);
        activeLease_ = &lease_;
        modbus.preTransmission(lease_.de() >= 0 ? preTransmission : nullptr);
        modbus.postTransmission(lease_.de() >= 0 ? postTransmission : nullptr);
    }

    ~ModbusTransaction()
    {
        if (lease_)
        {
            modbus.preTransmission(nullptr);
            modbus.postTransmission(nullptr);
            activeLease_ = nullptr;
        }
    }

    explicit operator bool() const { return static_cast<bool>(lease_); }

private:
    static void preTransmission() { activeLease_->setTransmit(true); }
    static void postTransmission() { activeLease_->setTransmit(false); }

    fw::bus::ModbusLease lease_;
    static fw::bus::ModbusLease *activeLease_;
};

fw::bus::ModbusLease *ModbusTransaction::activeLease_ = nullptr;

uint8_t send(const ModbusQuery &query, ModbusFunction function)
{
    if (!answerFilter.expect(query, function))
        return ModbusMaster::ku8MBResponseTimedOut;
    return function == ModbusFunction::ReadInput ? modbus.readInputRegisters(query.start, query.count)
                                                 : modbus.readHoldingRegisters(query.start, query.count);
}

uint8_t request(const ModbusQuery &query, ModbusFunction function, bool &repeat)
{
    const uint8_t result = send(query, function);
    // The codes from here on are of the library: no answer, a damaged one or a wrong one.
    if (result < modbus.ku8MBInvalidSlaveID || !repeat || fw::sensor::parkRequested())
        return result;
    repeat = false;
    if (!answerFilter.waitForSilence())
        return result;
    return send(query, function);
}

// Some modules know only one of the two functions for the same registers. One that
// refuses a function answers at once, so the other one is tried in the same read and
// kept for this slave. Without an answer the other function is not tried.
bool readRegisters(const ModbusQuery &query)
{
    bool repeat = query.repeat; // Once for the whole read.
    if (query.function != ModbusFunction::ReadInput)
        return request(query, query.function, repeat) == modbus.ku8MBSuccess;

    static std::bitset<UINT8_MAX + 1> holding; // Slaves that need ReadHolding.
    const bool first = holding[query.slave];
    for (const bool useHolding : {first, !first})
    {
        if (useHolding != first && !answerFilter.waitForSilence())
            return false;
        const uint8_t result =
            request(query, useHolding ? ModbusFunction::ReadHolding : ModbusFunction::ReadInput, repeat);
        if (result == modbus.ku8MBSuccess)
        {
            holding[query.slave] = useHolding;
            return true;
        }
        if (result != modbus.ku8MBIllegalFunction && result != modbus.ku8MBIllegalDataAddress)
            return false;
    }
    return false;
}

} // namespace

void fw::sensor::prepareModbus(const SensorInputs &inputs)
{
    log_d("MODBUS config");
    const ModbusTransaction transaction(inputs, inputs.modbus_address);
}

bool fw::sensor::readModbusSensor(const Reading &reading)
{
    const auto &inputs = reading.inputs;
    const int row = reading.trigger();
    const auto &sensor = inputs.sensor[row];
    const Family family = familyOfPort(sensor.port);
    const ModbusDriver *const driver = family == Family::none ? nullptr : modbusDrivers[unsigned(family)];
    if (!driver)
        return false;
    const unsigned index = portIndex(family, sensor.port);
    const ModbusQuery query = driver->query(index, sensor.address);
    if (!query.valid())
        return false;

    const ModbusTransaction transaction(inputs, static_cast<uint8_t>(query.slave));
    if (!transaction)
        return false;
    if (sensor.port == PORT_MODBUS_16)
        log_d("Modbus Reg=%d", query.start);
    if (!readRegisters(query))
        return false;

    const bool generic = families[unsigned(family)].address == AddressKind::Register;
    if (generic && !reading.accepts(row))
        return false;
    for (int i = generic ? row : 0; i < (generic ? row + 1 : SENSOR_NUMBER); ++i)
    {
        if (!reading.accepts(i))
            continue;
        const ModbusMeasurement measurement = driver->measurement(index, inputs.sensor[i].type);
        if (measurement.firstRegister < 0)
            continue;
        const uint16_t first = modbus.getResponseBuffer(measurement.firstRegister);
        const uint16_t low = measurement.lowRegister >= 0 ? modbus.getResponseBuffer(measurement.lowRegister) : 0;
        const double value = measurement.decode(first, low);
        if (generic)
            reading.publishRaw(i, value);
        else
            reading.publish(i, Measured::in(quantityOf(inputs.sensor[i].type).unit, value));
    }
    return true;
}
