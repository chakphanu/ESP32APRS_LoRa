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
    if (modbus.readHoldingRegisters(query.start, query.count) != modbus.ku8MBSuccess)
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
        reading.sample(i, measurement.decode(first, low));
    }
    return true;
}
