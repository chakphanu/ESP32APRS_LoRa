// A product with the BME280 alone. It links although the shared code is built without the
// source of any other driver or local input.
#include "hal.h"
#include "../../src/sensors/i2c_binding.h"
#include "sensor_drivers.h"
#include "sensors/monitor.h"
#include "sensors/support.h"
#include <cstring>

#include <cassert>
#include <cstdio>

using namespace fw::sensor;

int main()
{
    // A family that is left out keeps its identity.
    assert(familyOfPort(PORT_CCS811_I2C0) == Family::ccs811);
    assert(configuredI2cAddress(PORT_CCS811_I2C0) && sensorI2cController(PORT_CCS811_I2C1) == 1);
    assert(usesSensorModbus(PORT_M702) && sensorI2cController(PORT_SHT_I2C0) == 0);
    assert(familyOfPort(SENSOR_PORT_NUM) == Family::none && sensorI2cController(SENSOR_PORT_NUM) == -1);

    assert(addressedDrivers[unsigned(Family::bme280)] && !addressedDrivers[unsigned(Family::ccs811)]);
    assert(!i2cDrivers[unsigned(Family::sht)] && !modbusDrivers[unsigned(Family::m702)]);

    // Nothing reads its row in its place.
    const uint8_t leftOut[] = {PORT_CCS811_I2C0, PORT_BMP280_I2C0, PORT_SHT_I2C0, PORT_SI7021_I2C1,
                               PORT_MCP342x_I2C0, PORT_M702, PORT_MODBUS_16, PORT_ADC, PORT_CNT_0,
                               PORT_LOGIC, PORT_SAT_NUM, PORT_BATTERY, PORT_CPU_TEMP, SENSOR_PORT_NUM};
    for (const uint8_t port : leftOut) {
        SensorInputs inputs{};
        inputs.i2c_enable = inputs.i2c1_enable = true;
        inputs.sensor[0].enable = true;
        inputs.sensor[0].port = port;
        inputs.sensor[0].type = SENSOR_TEMPERATURE;
        inputs.sensor[0].address = 1;
        SensorCore core(sen);
        const Ticket ticket;
        const Reading reading(inputs, core, ticket);
        assert(initializeDevice(inputs, 0) == InitOutcome::Attempted);
        assert(!readDevice(reading));
        syncI2cInputs(inputs);
    }
    invalidateI2cDevices();
    assert(events.empty());

    // Such a row is told apart from one that failed: no row is served by it, and it gets
    // nothing from a row of another input.
    assert(portSupported(PORT_BME280_I2C0) && portSupported(PORT_BME280_I2C1));
    assert(portSupported(PORT_UART0) && portSupported(PORT_DS1820));
    assert(!portSupported(SENSOR_PORT_NUM) && !portSupported(UINT8_MAX));
    for (const uint8_t port : leftOut)
        assert(!portSupported(port));
    // A form still learns what a left out family takes.
    assert(inputFamilyCount() == familyCount);
    for (unsigned i = 0; i < inputFamilyCount(); ++i)
        assert(inputFamily(i).supported == (Family(i) == Family::bme280));
    const InputFamily absent = inputFamily(unsigned(Family::ccs811));
    assert(!std::strcmp(absent.address, "i2c") && absent.ports[0] == PORT_CCS811_I2C0 && absent.portCount == 2);
    assert(absent.usual == 90 && absent.lowest == 0x08 && absent.highest == 0x77);
    SensorInputs mixed{};
    for (auto &row : mixed.sensor) {
        row.enable = true;
        row.port = PORT_CCS811_I2C0;
        row.type = SENSOR_CO2;
        row.address = 0x5a;
    }
    mixed.sensor[0].port = PORT_BME280_I2C0;
    mixed.sensor[0].type = SENSOR_TEMPERATURE;
    mixed.sensor[0].address = 0x76;
    assert(servedRows(mixed.sensor) == 1);
    assert(measurementTargets(mixed, 0) == 1 && measurementTargets(mixed, 1) == 0);
    mixed.sensor[1].port = PORT_SAT_NUM;
    mixed.sensor[2].type = SENSOR_SAT_HDOP;
    assert(measurementTargets(mixed, 1) == 0 && servedRows(mixed.sensor) == 1);
    std::puts("A left out sensor keeps its identity and nothing reads it");
}
