#include "devices.h"
#include "modbus.h"
#include "i2c/axp2101.h"
#include "sensors/monitor.h"

namespace fw::sensor {

int modbusResponseRegister(uint8_t port, uint16_t type)
{
    if (port != PORT_M701 && port != PORT_M702)
        return -1;

    return modbusMeasurement(port, type).firstRegister;
}

namespace {

#if !FW_BOARD_HAS_AXP2101
bool batteryTarget(const SensorInfo &row)
{
#if defined(TTGO_T_Beam_S3_SUPREME_V3)
    if (row.type == SENSOR_BAT_PERCENT)
        return true;
#endif
#if defined(TTGO_T_Beam_S3_SUPREME_V3) || defined(HELTEC_HTIT_TRACKER) || \
    defined(HELTEC_V3_GPS) || defined(APRS_LORA_HT) || defined(T_BEAM_S3_1W) || defined(BUOY)
    return row.port == PORT_BATTERY && row.type == SENSOR_BAT_VOLTAGE;
#else
    (void)row;
    return false;
#endif
}
#endif

bool groupedTarget(const SensorInfo &trigger, const SensorInfo &row)
{
    if (trigger.port == PORT_BATTERY)
    {
#if FW_BOARD_HAS_AXP2101
        return axp2101BatteryRow(trigger) && axp2101BatteryRow(row);
#else
        // Legacy battery updates historically include disabled rows.
        return batteryTarget(row);
#endif
    }
    if (!row.enable)
        return false;

    // Both satellite ports publish the same two types across all ports.
    if (trigger.port == PORT_SAT_NUM || trigger.port == PORT_SAT_HDOP)
        return row.type == SENSOR_SAT_NUM || row.type == SENSOR_SAT_HDOP;
    if (row.port != trigger.port)
        return false;

    switch (trigger.port) {
    case PORT_ADC:
        return row.type == SENSOR_VOLTAGE || row.type == SENSOR_BAT_VOLTAGE ||
               row.type == SENSOR_CURRENT || row.type == SENSOR_POWER ||
               row.type == SENSOR_TEMPERATURE || row.type == SENSOR_WATER_TEMPERATURE;
    case PORT_M701: case PORT_M702: case PORT_PZEM:
        return row.address == trigger.address &&
               modbusMeasurement(trigger.port, row.type).firstRegister >= 0;
    case PORT_BME280_I2C0: case PORT_BME280_I2C1:
        return row.address == trigger.address &&
               (row.type == SENSOR_TEMPERATURE || row.type == SENSOR_HUMIDITY || row.type == SENSOR_PRESSURE);
    case PORT_BMP280_I2C0: case PORT_BMP280_I2C1:
        return row.address == trigger.address &&
               (row.type == SENSOR_TEMPERATURE || row.type == SENSOR_PRESSURE);
    case PORT_CCS811_I2C0: case PORT_CCS811_I2C1:
        return row.address == trigger.address &&
               (row.type == SENSOR_CO2 || row.type == SENSOR_TVOC);
    case PORT_SI7021_I2C0: case PORT_SI7021_I2C1:
    case PORT_SHT_I2C0: case PORT_SHT_I2C1:
    case PORT_AHT20_I2C0: case PORT_AHT20_I2C1:
        return row.type == SENSOR_TEMPERATURE || row.type == SENSOR_HUMIDITY;
    case PORT_INA219_I2C0: case PORT_INA219_I2C1:
        return row.type == SENSOR_VOLTAGE || row.type == SENSOR_CURRENT || row.type == SENSOR_POWER;
    case PORT_CPU_TEMP:
        return row.type == SENSOR_TEMPERATURE;
    default:
        return false;
    }
}

uint16_t rowTargets(const SensorInfo (&rows)[SENSOR_NUMBER], int trigger)
{
    const auto &source = rows[trigger];
    switch (source.port) {
    case PORT_MODBUS_16: case PORT_MODBUS_32:
    case PORT_MCP342x_I2C0: case PORT_ADS1115_I2C0: case PORT_ADS1115_I2C1:
        return uint16_t{1} << trigger;
    case PORT_CNT_0: case PORT_CNT_1: case PORT_LOGIC: {
        const int row = firstEnabledSensor(rows, source.port);
        return row < 0 ? 0 : uint16_t{1} << row;
    }
    default:
        break;
    }

    uint16_t targets = 0;
    for (int row = 0; row < SENSOR_NUMBER; ++row) {
        if (groupedTarget(source, rows[row]))
            targets |= uint16_t{1} << row;
    }
    return targets;
}

} // namespace

uint16_t servedRows(const SensorInfo (&rows)[SENSOR_NUMBER])
{
    uint16_t served = 0;
    for (int trigger = 0; trigger < SENSOR_NUMBER; ++trigger)
        if (rows[trigger].enable)
            served |= rowTargets(rows, trigger);
    return served;
}

uint16_t sharedRetryTriggers(const SensorInputs &inputs, int trigger)
{
    if (trigger < 0 || trigger >= SENSOR_NUMBER)
        return 0;
    const auto port = inputs.sensor[trigger].port;
    if (port != PORT_CNT_0 && port != PORT_CNT_1)
        return 0;

    // A repaired counter cannot immediately supply a valid sample to a
    // second due trigger. The whole channel shared the same outage.
    uint16_t triggers = 0;
    for (int i = 0; i < SENSOR_NUMBER; ++i)
        if (inputs.sensor[i].enable && inputs.sensor[i].port == port)
            triggers |= uint16_t{1} << i;
    return triggers;
}

uint16_t measurementTargets(const SensorInputs &inputs, int trigger)
{
    if (trigger < 0 || trigger >= SENSOR_NUMBER)
        return 0;

    // This mask is independent of deadlines, bus readiness and read success.
    return rowTargets(inputs.sensor, trigger);
}

uint16_t measurementTargets(const SensorInputs &inputs, int trigger, const SensorCore &core,
                            uint32_t scanMs, uint16_t &coveredRows)
{
    uint16_t targets = measurementTargets(inputs, trigger);
    if (trigger < 0 || trigger >= SENSOR_NUMBER)
        return targets;
    const auto port = inputs.sensor[trigger].port;
    const bool dueGroup = port == PORT_ADC || (FW_BOARD_HAS_AXP2101 && port == PORT_BATTERY);
    if (!dueGroup)
        return targets;

    targets &= ~coveredRows;
    for (int row = 0; row < SENSOR_NUMBER; ++row)
    {
        const uint16_t bit = uint16_t{1} << row;
        if ((targets & bit) && !core.due(row, scanMs))
            targets &= ~bit;
    }
    coveredRows |= targets;
    return targets;
}

} // namespace fw::sensor
