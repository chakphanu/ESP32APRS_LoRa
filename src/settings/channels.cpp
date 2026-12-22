#include "placed.h"
#include "settings/groups.h"

namespace fw::settings {
namespace {

// The arrays of the three stations have the same layout, so one table does for all.
constexpr size_t start = offsetof(Configuration, igate_tlm_avg);
#define CHANNEL_MEMBER(member) \
    StoreOf<std::remove_reference_t<decltype(Configuration::igate_tlm_##member[0])>>::value, \
    offsetof(Configuration, igate_tlm_##member) - start, sizeof(Configuration::igate_tlm_##member[0])
#define SAME_PLACE(member) \
    (offsetof(Configuration, digi_tlm_##member) - offsetof(Configuration, digi_tlm_avg) == offsetof(Configuration, igate_tlm_##member) - start && \
     offsetof(Configuration, trk_tlm_##member) - offsetof(Configuration, trk_tlm_avg) == offsetof(Configuration, igate_tlm_##member) - start)
static_assert(SAME_PLACE(sensor) && SAME_PLACE(PARM) && SAME_PLACE(UNIT) && SAME_PLACE(precision) && SAME_PLACE(factor) && SAME_PLACE(offset) && SAME_PLACE(EQNS));

constexpr uint16_t equation = offsetof(Configuration, igate_tlm_EQNS) - start;
constexpr Field rows[] = {
    {"sensor", nullptr, Kind::Number, 0, SENSOR_NUMBER, Whole, CHANNEL_MEMBER(sensor)},
    {"name", nullptr, Kind::Text, 0, 0, 0, CHANNEL_MEMBER(PARM)},
    {"unit", nullptr, Kind::Text, 0, 0, 0, CHANNEL_MEMBER(UNIT)},
    {"precision", nullptr, Kind::Number, 0, 5, Whole, CHANNEL_MEMBER(precision)},
    {"factor", nullptr, Kind::Number, -1000000, 1000000, 0, CHANNEL_MEMBER(factor)},
    {"offset", nullptr, Kind::Number, -1000000, 1000000, 0, CHANNEL_MEMBER(offset)},
    {"factor_a", nullptr, Kind::Number, -1000000, 1000000, Advanced, Store::F32, equation, sizeof(float)},
    {"factor_b", nullptr, Kind::Number, -1000000, 1000000, Advanced, Store::F32, equation + sizeof(float), sizeof(float)},
    {"factor_c", nullptr, Kind::Number, -1000000, 1000000, Advanced, Store::F32, equation + 2 * sizeof(float), sizeof(float)},
};
#undef CHANNEL_MEMBER
#undef SAME_PLACE
constexpr uint16_t factors = sizeof(Configuration::igate_tlm_EQNS[0]);
constexpr auto channel = place(rows, {1, sizeof(Configuration::igate_tlm_PARM[0]), sizeof(Configuration::igate_tlm_UNIT[0]), 1,
                                      sizeof(float), sizeof(float), factors, factors, factors});
static_assert(channel.size <= maxDraft);

constexpr auto sensors = [] {
    std::array<Option, 1 + SENSOR_NUMBER> options{};
    for (unsigned i = 0; i <= SENSOR_NUMBER; ++i)
        options[i].value = i;
    return options;
}();

void narrow(unsigned index, const void *, Limits &limits)
{
    if (!index)
        limits.options = {sensors.data(), sensors.size()};
}

} // namespace

extern const Group channelGroup = channel.group(narrow);

} // namespace fw::settings
