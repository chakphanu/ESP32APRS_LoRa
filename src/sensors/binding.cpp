#include "devices.h"
#include "board/profile.h"
#include "i2c/axp2101.h"
#include "sensor_drivers.h"
#include "i2c_binding.h"
#include "bus/i2c_device.h"
#include "sensors/monitor.h"
#include "sensors/support.h"

namespace fw::sensor {

namespace {

// The rows that one reading of the battery updates.
#if FW_HAS_AXP2101
bool batteryGroup(const SensorInfo &trigger, const SensorInfo &row)
{
    return axp2101BatteryRow(trigger) && axp2101BatteryRow(row);
}
#elif FW_HAS_BATTERY_ADC
// Legacy battery updates historically include disabled rows.
bool batteryGroup(const SensorInfo &, const SensorInfo &row)
{
    return row.port == PORT_BATTERY && row.type == SENSOR_BAT_VOLTAGE;
}
#else
bool batteryGroup(const SensorInfo &, const SensorInfo &) { return false; }
#endif

bool groupedTarget(const SensorInfo &trigger, const SensorInfo &row)
{
    if (trigger.port == PORT_BATTERY)
    {
        return batteryGroup(trigger, row);
    }
    // The satellite types also come to rows of other ports.
    if (!row.enable || !portSupported(row.port))
        return false;

    // Both satellite ports publish the same two types across all ports.
    if (trigger.port == PORT_SAT_NUM || trigger.port == PORT_SAT_HDOP)
        return row.type == SENSOR_SAT_NUM || row.type == SENSOR_SAT_HDOP;
    if (row.port != trigger.port)
        return false;

    if (trigger.port == PORT_ADC)
        // With the right equation a voltage stands for any quantity. Rain is a sum.
        return row.type != SENSOR_NONE && row.type < quantityCount && row.type != SENSOR_RAIN;
    if (trigger.port == PORT_CPU_TEMP)
        return row.type == SENSOR_TEMPERATURE;

    const Family family = familyOfPort(trigger.port);
    if (family == Family::none)
        return false;
    const SensorFamily &identity = families[unsigned(family)];
    // Where a row chooses the address, another one names another device.
    if ((identity.address == AddressKind::I2c || identity.address == AddressKind::Unit) &&
        row.address != trigger.address)
        return false;
    return row.type < 64 && (identity.quantities >> row.type & 1);
}

uint16_t rowTargets(const SensorInfo (&rows)[SENSOR_NUMBER], int trigger)
{
    const auto &source = rows[trigger];
    if (!portSupported(source.port))
        return 0;
    const Family family = familyOfPort(source.port);
    if (family != Family::none) {
        // Each of these rows asks for its own register or channel.
        const AddressKind kind = families[unsigned(family)].address;
        if (kind == AddressKind::Register || kind == AddressKind::Channel)
            return uint16_t{1} << trigger;
    }
    switch (source.port) {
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

// The words of product/catalog.toml.
const char *addressName(AddressKind kind)
{
    switch (kind) {
    case AddressKind::I2c: return "i2c";
    case AddressKind::Fixed: return "fixed";
    case AddressKind::Probed: return "probed";
    case AddressKind::Channel: return "channel";
    case AddressKind::Pin: return "pin";
    case AddressKind::Unit: return "unit";
    case AddressKind::Register: return "register";
    case AddressKind::Unused: break;
    }
    return "unused";
}

// The ends of what I2cDevice and the external converters take.
constexpr uint16_t lowestI2c = 0x08, highestI2c = 0x77, highestChannel = 3;
static_assert(!bus::I2cDevice::approved(0, lowestI2c - 1).isBound() && bus::I2cDevice::approved(0, lowestI2c).isBound());
static_assert(bus::I2cDevice::approved(0, highestI2c).isBound() && !bus::I2cDevice::approved(0, highestI2c + 1).isBound());
static_assert(validExternalAdcChannel(highestChannel) && !validExternalAdcChannel(highestChannel + 1));

} // namespace

unsigned inputFamilyCount()
{
    return familyCount;
}

InputFamily inputFamily(unsigned index)
{
    const SensorFamily &family = families[index];
    InputFamily input{{family.ports[0], family.ports[1]}, family.portCount, addressName(family.address),
                      family.usualAddress, 0, 0, selected::byFamily[index]};
    if (family.address == AddressKind::I2c) {
        // Without a usual address of its own it is that of the BME280 and BMP280 of the board.
        if (!input.usual)
            input.usual = board::profile.bmeAddress;
        input.lowest = lowestI2c;
        input.highest = highestI2c;
    } else if (family.address == AddressKind::Channel) {
        input.highest = highestChannel;
    }
    return input;
}

bool portSupported(uint8_t port)
{
    if (port >= SENSOR_PORT_NUM)
        return false;
    // Without a family: the UART and bus numbers, which nothing reads but the satellite
    // types can fill, and the one-wire stub of readDevice().
    const Family family = familyOfPort(port);
    return family == Family::none || selected::byFamily[unsigned(family)];
}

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
    const bool dueGroup = port == PORT_ADC || (fw::board::pmuMeasuresBattery && port == PORT_BATTERY);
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
