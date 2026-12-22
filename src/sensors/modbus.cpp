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
#include "modbus.h"
#include "bus/uart.h"
#include <Arduino.h>
#include <ModbusMaster.h>
#include <bitset>

extern ModbusMaster modbus;

namespace {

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
        modbus.begin(slave, *lease_.stream());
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

using fw::sensor::ModbusFunction;
using fw::sensor::ModbusQuery;

uint8_t request(const ModbusQuery &query, ModbusFunction function)
{
    return function == ModbusFunction::ReadInput ? modbus.readInputRegisters(query.start, query.count)
                                                 : modbus.readHoldingRegisters(query.start, query.count);
}

// Some modules know only one of the two functions for the same registers. One that
// refuses a function answers at once, so the other one is tried in the same read and
// kept for this slave. Without an answer there is no second wait.
bool readRegisters(const ModbusQuery &query)
{
    if (query.function != ModbusFunction::ReadInput)
        return request(query, query.function) == modbus.ku8MBSuccess;

    static std::bitset<UINT8_MAX + 1> holding; // Slaves that need ReadHolding.
    const bool first = holding[query.slave];
    for (const bool useHolding : {first, !first})
    {
        if (useHolding != first)
            delay(5); // More than the 3.5 characters of silence between frames at 9600 baud.
        const uint8_t result = request(query, useHolding ? ModbusFunction::ReadHolding : ModbusFunction::ReadInput);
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
    const ModbusQuery query = modbusQuery(sensor.port, sensor.address);
    if (!query.valid())
        return false;

    const ModbusTransaction transaction(inputs, static_cast<uint8_t>(query.slave));
    if (!transaction)
        return false;
    if (sensor.port == PORT_MODBUS_16)
        log_d("Modbus Reg=%d", query.start);
    if (!readRegisters(query))
        return false;

    const bool generic = sensor.port == PORT_MODBUS_16 || sensor.port == PORT_MODBUS_32;
    if (generic && !reading.accepts(row))
        return false;
    for (int i = generic ? row : 0; i < (generic ? row + 1 : SENSOR_NUMBER); ++i)
    {
        if (!reading.accepts(i))
            continue;
        const ModbusMeasurement measurement = modbusMeasurement(sensor.port, inputs.sensor[i].type);
        if (measurement.firstRegister < 0)
            continue;
        const uint16_t first = modbus.getResponseBuffer(measurement.firstRegister);
        const uint16_t low = measurement.lowRegister >= 0 ? modbus.getResponseBuffer(measurement.lowRegister) : 0;
        const Unit unit = quantityOf(inputs.sensor[i].type).unit;
        const double value = measurement.decode(first, low, unit);
        if (generic)
            reading.publishRaw(i, value);
        else
            reading.publish(i, Measured::in(unit, value));
    }
    return true;
}
