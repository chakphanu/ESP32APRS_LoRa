#include "core/table.h"
#include "placed.h"
#include "core/features.h"
#include "settings/groups.h"
#include "intervals.h"

// The telemetry of the device itself: five numbers and eight bits.
namespace fw::settings {
namespace {

constexpr Field allSystemRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, tlm0_en)},
    {"callsign", nullptr, Kind::Text, 0, 0, Call | Drives, SETTINGS_MEMBER(Configuration, tlm0_mycall)},
    {"ssid", nullptr, Kind::Number, 0, 15, Whole | Ssid, SETTINGS_MEMBER(Configuration, tlm0_ssid)},
    {"path", nullptr, Kind::Number, 0, 16, Whole, SETTINGS_MEMBER(Configuration, tlm0_path)},
    {"comment", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, tlm0_comment)},
    // Zero would send without a pause.
    {"interval", "s", Kind::Number, shortest::telemetry, 65535, Whole, SETTINGS_MEMBER(Configuration, tlm0_data_interval)},
    {"names_interval", "s", Kind::Number, shortest::telemetry, 65535, Whole, SETTINGS_MEMBER(Configuration, tlm0_info_interval)},
    {"via_rf", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, tlm0_2rf)},
    fw::table::from<Field>(fw::feature::rf2),
    {"via_rf2", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, tlm0_2rf2)},
    fw::table::from<Field>(true),
    {"via_inet", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, tlm0_2inet)},
};
constexpr auto systemRows = fw::table::kept<allSystemRows>();
constexpr auto system = place(systemRows);

// The numbers and the bits share three arrays: the bits follow the five numbers.
#define CHANNEL_MEMBER(member, first)                                                              \
    StoreOf<std::remove_reference_t<decltype(Configuration::member[0])>>::value,                   \
    offsetof(Configuration, member) + first * sizeof(Configuration::member[0]), sizeof(Configuration::member[0])
constexpr uint16_t nameSize = sizeof(Configuration::tlm0_PARM[0]), unitSize = sizeof(Configuration::tlm0_UNIT[0]);
constexpr uint16_t factors = sizeof(Configuration::tlm0_EQNS[0]), equation = offsetof(Configuration, tlm0_EQNS);
constexpr float lastCounter = fw::feature::pppos ? 10 : 9; // the modem has the last one

constexpr Field numberRows[] = {
    {"counter", nullptr, Kind::Number, 0, lastCounter, Whole, CHANNEL_MEMBER(tml0_data_channel, 0)},
    {"name", nullptr, Kind::Text, 0, 0, 0, CHANNEL_MEMBER(tlm0_PARM, 0)},
    {"unit", nullptr, Kind::Text, 0, 0, 0, CHANNEL_MEMBER(tlm0_UNIT, 0)},
    {"factor_a", nullptr, Kind::Number, -1000000, 1000000, 0, Store::F32, equation, sizeof(float)},
    {"factor_b", nullptr, Kind::Number, -1000000, 1000000, 0, Store::F32, equation + sizeof(float), sizeof(float)},
    {"factor_c", nullptr, Kind::Number, -1000000, 1000000, 0, Store::F32, equation + 2 * sizeof(float), sizeof(float)},
};
constexpr auto numbers = place(numberRows, {1, nameSize, unitSize, factors, factors, factors});

constexpr Field bitRows[] = {
    {"state", nullptr, Kind::Number, 0, 8, Whole, CHANNEL_MEMBER(tml0_data_channel, telemetryNumbers)},
    {"name", nullptr, Kind::Text, 0, 0, 0, CHANNEL_MEMBER(tlm0_PARM, telemetryNumbers)},
    {"unit", nullptr, Kind::Text, 0, 0, 0, CHANNEL_MEMBER(tlm0_UNIT, telemetryNumbers)},
    {"active_high", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, offsetof(Configuration, tlm0_BITS_Active), 1},
};
#undef CHANNEL_MEMBER
constexpr auto bits = place(bitRows, {1, nameSize, unitSize, 0});
constexpr unsigned activeHigh = bits.at("active_high");
// All but the last field have a place of their own.
constexpr Group ownPlaces{bits.fields.data(), activeHigh, bits.size, nullptr, nullptr, nullptr, bits.places.data()};
static_assert(system.size <= maxDraft && numbers.size <= maxDraft && bits.size <= maxDraft);
static_assert(sizeof(Configuration::tml0_data_channel) == telemetryNumbers + telemetryBits);

void readBit(const void *live, void *draft, unsigned row)
{
    readLive(ownPlaces, live, draft, row);
    static_cast<bool *>(draft)[bits.fields[activeHigh].offset] =
        static_cast<const Configuration *>(live)->tlm0_BITS_Active >> row & 1;
}

void writeBit(void *live, const void *draft, unsigned row)
{
    writeLive(ownPlaces, live, draft, row);
    uint8_t &active = static_cast<Configuration *>(live)->tlm0_BITS_Active;
    active = (active & ~(1u << row)) | bits.flag(activeHigh, draft) << row;
}

} // namespace

extern const Group telemetryGroup = system.group();
extern const Group telemetryNumberGroup = numbers.group();
extern const Group telemetryBitGroup{bits.fields.data(), bits.fields.size(), bits.size, nullptr, readBit, writeBit};

} // namespace fw::settings
