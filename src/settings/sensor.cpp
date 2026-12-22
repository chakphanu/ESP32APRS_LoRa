#include "../config/normalize.h"
#include "settings/groups.h"
#include "sensors/inputs.h"
#include "sensors/raw_inputs.h"
#include <cstring>

namespace fw::settings {
namespace {

constexpr uint16_t factor(unsigned index) { return offsetof(SensorInfo, eqns) + index * sizeof(float); }

constexpr Field fields[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(SensorInfo, enable)},
    {"type", nullptr, Kind::Number, 0, SENSOR_NAME_NUM - 1, Whole | Drives, SETTINGS_MEMBER(SensorInfo, type)},
    {"name", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(SensorInfo, parm)},
    {"unit", nullptr, Kind::Text, 0, 0, 0, Store::Chars, offsetof(SensorInfo, unit), unitBytes + 1},
    {"input", nullptr, Kind::Number, 0, SENSOR_PORT_NUM - 1, Whole | Drives, SETTINGS_MEMBER(SensorInfo, port)},
    {"address", nullptr, Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(SensorInfo, address)},
    {"sample_time", "s", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(SensorInfo, samplerate)},
    {"average_time", "s", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(SensorInfo, averagerate)},
    {"factor_a", nullptr, Kind::Number, -1000000, 1000000, Advanced, Store::F32, factor(0), sizeof(float)},
    {"factor_b", nullptr, Kind::Number, -1000000, 1000000, Advanced, Store::F32, factor(1), sizeof(float)},
    {"factor_c", nullptr, Kind::Number, -1000000, 1000000, Advanced, Store::F32, factor(2), sizeof(float)},
};
static_assert(sizeof(SensorInfo) <= maxDraft);

void narrow(unsigned index, const void *draft, Limits &limits)
{
    const auto &row = *static_cast<const SensorInfo *>(draft);
    switch (fields[index].offset)
    {
    case offsetof(SensorInfo, address): limits.hex = configuredI2cAddress(row.port); break;
    // The last type has a unit of the user, so it needs an input without one.
    case offsetof(SensorInfo, type): limits.max -= !sensor::givesRawNumber(row.port, SENSOR_OTHER); break;
    case offsetof(SensorInfo, unit): limits.active = row.type == SENSOR_OTHER; break;
    default: break;
    }
}
static_assert(SENSOR_OTHER == SENSOR_NAME_NUM - 1);

// The type decides on the unit.
void settle(void *draft)
{
    auto &row = *static_cast<SensorInfo *>(draft);
    if (row.type != SENSOR_OTHER)
        strcpy(row.unit, sensor::unitText(sensor::quantityOf(row.type).unit));
}

} // namespace

extern const Group sensorGroup{fields, sizeof(fields) / sizeof(fields[0]), sizeof(SensorInfo), narrow, nullptr, nullptr, nullptr, settle};

} // namespace fw::settings
