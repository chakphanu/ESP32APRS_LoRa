#include "sensor_units.h"

#include "config.h"
#include "sensor.h"
#include "weather/data.h"
#include <cmath>
#include <cstring>

namespace fw::settings {
namespace {

constexpr float milli = 1000;
constexpr unsigned currentField = 24; // I of the weather report
static_assert(WX_IBAT == 1 << currentField && currentField < WX_SENSOR_NUM);

bool isIna219(const SensorInfo &row)
{
    return row.port == PORT_INA219_I2C0 || row.port == PORT_INA219_I2C1;
}

bool isMilliUnit(const SensorInfo &row)
{
    return std::strcmp(row.unit, row.type == SENSOR_POWER ? "mW" : "mA") == 0;
}

// The driver does not know the unit of what these inputs measure.
bool hasOwnScale(const SensorInfo &row)
{
    switch (row.port)
    {
    case PORT_ADC:
    case PORT_ADS1115_I2C0:
    case PORT_ADS1115_I2C1:
    case PORT_MCP342x_I2C0:
    case PORT_MODBUS_16:
    case PORT_MODBUS_32:
        return true;
    default:
        return false;
    }
}

void setBaseUnit(SensorInfo &row)
{
    std::strcpy(row.unit, row.type == SENSOR_POWER ? "W" : "A");
}

struct RowChange
{
    bool settings; // The row itself has changed.
    bool smaller;  // Its number is now a thousandth of what it was.
};

RowChange convertRow(SensorInfo &row, bool sentAsCurrent)
{
    float &square = row.eqns[0];
    float &factor = row.eqns[1];
    float &constant = row.eqns[2];

    if (isIna219(row) && (row.type == SENSOR_CURRENT || row.type == SENSOR_POWER))
    {
        if (square != 0)
            return {false, false};
        if (std::fabs(factor - 0.001f) < 1e-6f) // From mA to A by hand.
        {
            factor = 1;
            setBaseUnit(row);
            return {true, false};
        }
        if (isMilliUnit(row))
        {
            constant /= milli;
            setBaseUnit(row);
            return {true, true};
        }
        // The driver alone has changed the number.
        return {false, constant == 0};
    }
    if (row.type != SENSOR_CURRENT)
        return {false, false};
    if (row.port == PORT_PZEM && square == 0 && factor == milli) // From A to mA by hand.
    {
        factor = 1;
        constant /= milli;
        setBaseUnit(row);
        return {true, true};
    }
    if (hasOwnScale(row) && sentAsCurrent && isMilliUnit(row))
    {
        for (float &value : row.eqns)
            value /= milli;
        setBaseUnit(row);
        return {true, true};
    }
    return {false, false};
}

// Three decimals more send the same number. With more than two there is no room.
bool convertChannels(uint16_t smallerRows, const uint8_t (&sensor)[5], uint8_t (&precision)[5], float (&offset)[5])
{
    bool changed = false;
    for (unsigned i = 0; i < 5; ++i)
    {
        if (sensor[i] == 0 || sensor[i] > SENSOR_NUMBER || !(smallerRows >> (sensor[i] - 1) & 1) || precision[i] > 2)
            continue;
        precision[i] += 3;
        offset[i] /= milli;
        changed = true;
    }
    return changed;
}

} // namespace

bool convertSensorUnits(Configuration &settings)
{
    static_assert(SENSOR_NUMBER <= 16);
    bool changed = false;
    uint16_t smallerRows = 0;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        const bool sentAsCurrent = settings.wx_sensor_enable[currentField] && settings.wx_sensor_ch[currentField] == i + 1;
        const RowChange change = convertRow(settings.sensor[i], sentAsCurrent);
        changed |= change.settings;
        if (change.smaller)
            smallerRows |= uint16_t{1} << i;
    }
    changed |= convertChannels(smallerRows, settings.trk_tlm_sensor, settings.trk_tlm_precision, settings.trk_tlm_offset);
    changed |= convertChannels(smallerRows, settings.digi_tlm_sensor, settings.digi_tlm_precision, settings.digi_tlm_offset);
    changed |= convertChannels(smallerRows, settings.igate_tlm_sensor, settings.igate_tlm_precision, settings.igate_tlm_offset);
    return changed;
}

} // namespace fw::settings
