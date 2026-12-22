#include "../config/normalize.h"
#include "settings/groups.h"
#include "sensors/inputs.h"

namespace fw::settings {
namespace {

constexpr uint16_t factor(unsigned index) { return offsetof(SensorInfo, eqns) + index * sizeof(float); }

constexpr Field fields[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(SensorInfo, enable)},
    {"type", nullptr, Kind::Number, 0, SENSOR_NAME_NUM - 1, Whole, SETTINGS_MEMBER(SensorInfo, type)},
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
    if (fields[index].offset == offsetof(SensorInfo, address))
        limits.hex = configuredI2cAddress(static_cast<const SensorInfo *>(draft)->port);
}

} // namespace

extern const Group sensorGroup{fields, sizeof(fields) / sizeof(fields[0]), sizeof(SensorInfo), narrow};

} // namespace fw::settings
