#include "aprs/packet_type.h"
#include "settings/groups.h"

namespace fw::settings {
namespace {

constexpr Field fields[] = {
    {"pass_message", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 0, 1},
    {"pass_position", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 1, 1},
    {"pass_object", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 2, 1},
    {"pass_item", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 3, 1},
    {"pass_weather", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 4, 1},
    {"pass_telemetry", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 5, 1},
    {"pass_status", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 6, 1},
    {"pass_query", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 7, 1},
    {"pass_buoy", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 8, 1},
    {"pass_mice", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 9, 1},
    {"pass_thirdparty", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 10, 1},
    {"pass_all", nullptr, Kind::Flag, 0, 1, Whole | Drives, Store::Bool, 11, 1}, // only toward the Internet
};
constexpr uint16_t bits[] = {FILTER_MESSAGE, FILTER_POSITION, FILTER_OBJECT, FILTER_ITEM, FILTER_WX,
                             FILTER_TELEMETRY, FILTER_STATUS, FILTER_QUERY, FILTER_BUOY, FILTER_MICE, FILTER_THIRDPARTY,
                             FILTER_ENABLE_ALL};
constexpr unsigned count = sizeof(fields) / sizeof(fields[0]), all = count - 1;
static_assert(count == sizeof(bits) / sizeof(bits[0]));
constexpr uint16_t bitsOf(unsigned n) { return n ? bits[n - 1] | bitsOf(n - 1) : 0; }
static_assert(bitsOf(all) == FILTER_KINDS, "AT takes the bits that the page has");

template <unsigned N> void read(const void *live, void *draft, unsigned)
{
    for (unsigned i = 0; i < N; ++i)
        static_cast<bool *>(draft)[i] = *static_cast<const uint16_t *>(live) & bits[i];
}

// A packet passes when one of its bits is set. A bit without a field stays as it is.
template <unsigned N> void write(void *live, const void *draft, unsigned)
{
    uint16_t &filter = *static_cast<uint16_t *>(live);
    for (unsigned i = 0; i < N; ++i)
        filter = static_cast<const bool *>(draft)[i] ? filter | bits[i] : filter & ~bits[i];
}

void narrow(unsigned index, const void *draft, Limits &limits)
{
    limits.active = index == all || !static_cast<const bool *>(draft)[all];
}

} // namespace

extern const Group filterGroup{fields, all, all, nullptr, read<all>, write<all>};
extern const Group uplinkFilterGroup{fields, count, count, narrow, read<count>, write<count>};

} // namespace fw::settings
