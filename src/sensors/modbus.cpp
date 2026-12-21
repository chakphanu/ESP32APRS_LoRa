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

using fw::sensor::Reading;

static bool getM701Modbus(const Reading &reading, ModbusMaster &node)
{
    const uint8_t result = node.readHoldingRegisters(0x0002, 7);
    if (result == node.ku8MBSuccess)
    {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
        {
            if (!reading.accepts(i))
                continue;
            const int index = fw::sensor::modbusResponseRegister(PORT_M701, reading.inputs.sensor[i].type);
            if (index >= 0)
                reading.sample(i, node.getResponseBuffer(index));
        }
        return true;
    }
    return false;
}

static bool getM702Modbus(const Reading &reading, ModbusMaster &node)
{
    const uint8_t result = node.readHoldingRegisters(0x0006, 5);
    if (result == node.ku8MBSuccess)
    {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
        {
            if (!reading.accepts(i))
                continue;
            const int index = fw::sensor::modbusResponseRegister(PORT_M702, reading.inputs.sensor[i].type);
            if (index < 0)
                continue;
            double value = (double)node.getResponseBuffer(index);
            if (index >= 3)
                value /= 10.0f; // Temperature and humidity
            reading.sample(i, value);
        }
        return true;
    }
    return false;
}

static bool getPZEMModbus(const Reading &reading, ModbusMaster &node)
{
    uint8_t result;

    result = node.readHoldingRegisters(0x0000, 9);
    if (result == node.ku8MBSuccess)
    {
        for (int i = 0; i < SENSOR_NUMBER; i++)
        {
            if (!reading.accepts(i)) continue;
            if (reading.inputs.sensor[i].type == SENSOR_VOLTAGE)
            {
                double val = (double)node.getResponseBuffer(0); // Voltage 0x0000
                val *= 0.1F; //to value 0.1V
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_CURRENT)
            {
                uint32_t val32 = (uint32_t)node.getResponseBuffer(2); // Current 0x0002 MSB
                val32 <<= 16;
                val32 |= (uint32_t)node.getResponseBuffer(1); // Current 0x000 LSB
                double val = (double)val32*0.001F; //to value 0.001A
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_POWER)
            {
                uint32_t val32 = (uint32_t)node.getResponseBuffer(4); // Power 0x0004 MSB
                val32 <<= 16;
                val32 |= (uint32_t)node.getResponseBuffer(3); // Power 0x0003 LSB
                double val = (double)val32*0.1F; //to value 0.1W
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_ENERGY)
            {
                uint32_t val32 = (uint32_t)node.getResponseBuffer(6); // Energy 0x0006 MSB
                val32 <<= 16;
                val32 |= (uint32_t)node.getResponseBuffer(5); // Energy 0x0005 LSB
                double val = (double)val32; //to value 1W
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_FREQ)
            {
                double val = (double)node.getResponseBuffer(7); // Frequency 0x0007
                val *= 0.1F; //to value 0.1Hz
                reading.sample(i, val);
            }
            else if (reading.inputs.sensor[i].type == SENSOR_PF)
            {
                double val = (double)node.getResponseBuffer(8); // Frequency 0x0008
                val *= 0.01F; //to value 0.01
                reading.sample(i, val);
            }
        }
        return true;
    }
    return false;
}

static bool getModbus16Bit(const Reading &reading, ModbusMaster &node, int i)
{
    uint8_t result;
    uint16_t addr = reading.inputs.sensor[i].address % 1000;
    log_d("Modbus Reg=%d",addr);
    result = node.readHoldingRegisters(addr, 1);
    if (result == node.ku8MBSuccess)
    {
        if (reading.accepts(i))
        {
            double val = (double)node.getResponseBuffer(0); // 0x0000
            reading.sample(i, val);
            return true;
        }
    }
    return false;
}

static bool getModbus32Bit(const Reading &reading, ModbusMaster &node, int i)
{
    uint8_t result;
    uint16_t addr = reading.inputs.sensor[i].address % 1000;

    result = node.readHoldingRegisters(addr, 2);
    if (result == node.ku8MBSuccess)
    {
        if (reading.accepts(i))
        {
            uint32_t val32 = (uint32_t)node.getResponseBuffer(0); // MSB
            val32 <<= 16;
            val32 |= (uint32_t)node.getResponseBuffer(1); // LSB
            double val = (double)val32;                   // to value double
            reading.sample(i, val);
            return true;
        }
    }
    return false;
}

bool fw::sensor::readModbusSensor(const Reading &reading)
{
    const auto &inputs = reading.inputs;
    const int row = reading.trigger();
    const auto &sensor = inputs.sensor[row];
    const bool generic = sensor.port == PORT_MODBUS_16 || sensor.port == PORT_MODBUS_32;
    const ModbusTransaction transaction(inputs, generic ? sensor.address / 1000 : sensor.address);
    if (!transaction)
        return false;
    switch (sensor.port)
    {
    case PORT_M701: return getM701Modbus(reading, modbus);
    case PORT_M702: return getM702Modbus(reading, modbus);
    case PORT_PZEM: return getPZEMModbus(reading, modbus);
    case PORT_MODBUS_16: return getModbus16Bit(reading, modbus, row);
    case PORT_MODBUS_32: return getModbus32Bit(reading, modbus, row);
    default: return false;
    }
}
