#include "settings/groups.h"
#include "sensor.h"

namespace fw::settings {
namespace {

constexpr uint16_t factor(unsigned index) { return offsetof(SensorInfo, eqns) + index * sizeof(float); }

constexpr Field fields[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(SensorInfo, enable)},
    {"type", nullptr, Kind::Number, 0, SENSOR_NAME_NUM - 1, Whole, SETTINGS_MEMBER(SensorInfo, type)},
    {"name", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(SensorInfo, parm)},
    {"unit", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(SensorInfo, unit)},
    {"input", nullptr, Kind::Number, 0, SENSOR_PORT_NUM - 1, Whole, SETTINGS_MEMBER(SensorInfo, port)},
    {"address", nullptr, Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(SensorInfo, address)},
    {"sample_time", "s", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(SensorInfo, samplerate)},
    {"average_time", "s", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(SensorInfo, averagerate)},
    {"factor_a", nullptr, Kind::Number, -1000000, 1000000, Advanced, Store::F32, factor(0), sizeof(float)},
    {"factor_b", nullptr, Kind::Number, -1000000, 1000000, Advanced, Store::F32, factor(1), sizeof(float)},
    {"factor_c", nullptr, Kind::Number, -1000000, 1000000, Advanced, Store::F32, factor(2), sizeof(float)},
};
static_assert(sizeof(SensorInfo) <= maxDraft);

} // namespace

extern const Group sensorGroup{fields, sizeof(fields) / sizeof(fields[0]), sizeof(SensorInfo)};

} // namespace fw::settings
