#include "core/features.h"
#include "core/table.h"
#include "placed.h"
#include "settings/groups.h"
#include "intervals.h"

namespace fw::settings {
namespace {

constexpr Field allReportRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, trk_en)},
    {"callsign", nullptr, Kind::Text, 0, 0, Call | Drives, SETTINGS_MEMBER(Configuration, trk_mycall)},
    {"ssid", nullptr, Kind::Number, 0, 15, Whole | Ssid, SETTINGS_MEMBER(Configuration, trk_ssid)},
    {"object", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, trk_item)},
    {"path", nullptr, Kind::Number, 0, 16, Whole, SETTINGS_MEMBER(Configuration, trk_path)},
    {"comment", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, trk_comment)},
    {"timestamp", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, trk_timestamp)},
    {"compress", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, trk_compress)},
    {"mice_type", nullptr, Kind::Number, 0, 8, Whole, SETTINGS_MEMBER(Configuration, trk_mice_type)},
    {"send_altitude", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, trk_altitude)},
    {"via_rf", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, trk_loc2rf)},
    fw::table::from<Field>(fw::feature::rf2),
    {"via_rf2", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, trk_loc2rf2)},
    fw::table::from<Field>(true),
    {"via_inet", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, trk_loc2inet)},
    {"status", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, trk_status)},
    {"status_interval", "s", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(Configuration, trk_sts_interval)},
    {"telemetry_every", nullptr, Kind::Number, 0, 255, Whole, SETTINGS_MEMBER(Configuration, trk_tlm_interval)},
    {"ask_rssi", nullptr, Kind::Flag, 0, 1, Whole | Advanced, SETTINGS_MEMBER(Configuration, trk_rssi)},
    {"ask_snr", nullptr, Kind::Flag, 0, 1, Whole | Advanced, SETTINGS_MEMBER(Configuration, trk_snr)},
    {"ask_freq_error", nullptr, Kind::Flag, 0, 1, Whole | Advanced, SETTINGS_MEMBER(Configuration, trk_freqerr)},
};
constexpr auto reportRows = fw::table::kept<allReportRows>();
constexpr auto report = place(reportRows);

void narrowReport(unsigned index, const void *draft, Limits &limits)
{
    constexpr unsigned compress = report.at("compress");
    if (index == report.at("mice_type"))
        limits.active = report.flag(compress, draft);
}

constexpr Field positionRows[] = {
    {"use_gnss", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, trk_gps)},
    {"latitude", "\u00b0", Kind::Number, -90, 90, 0, SETTINGS_MEMBER(Configuration, trk_lat)},
    {"longitude", "\u00b0", Kind::Number, -180, 180, 0, SETTINGS_MEMBER(Configuration, trk_lon)},
    {"altitude", "m", Kind::Number, 0, 10000, 0, SETTINGS_MEMBER(Configuration, trk_alt)},
    {"smart", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, trk_smartbeacon)},
    // Only for a position that is fixed or sent without SmartBeacon.
    {"interval", "s", Kind::Number, shortest::tracker, 65535, Whole, SETTINGS_MEMBER(Configuration, trk_interval)},
    {"symbol", nullptr, Kind::Text, 0, 0, Symbol, SETTINGS_MEMBER(Configuration, trk_symbol)},
    // Only for SmartBeacon.
    {"symbol_moving", nullptr, Kind::Text, 0, 0, Symbol, SETTINGS_MEMBER(Configuration, trk_symmove)},
    {"symbol_standing", nullptr, Kind::Text, 0, 0, Symbol, SETTINGS_MEMBER(Configuration, trk_symstop)},
    {"slow_speed", "km/h", Kind::Number, 1, 250, Whole | Drives, SETTINGS_MEMBER(Configuration, trk_lspeed)},
    {"fast_speed", "km/h", Kind::Number, 10, 1000, Whole, SETTINGS_MEMBER(Configuration, trk_hspeed)},
    {"standing_interval", "s", Kind::Number, shortest::standing, 3600, Whole, SETTINGS_MEMBER(Configuration, trk_slowinterval)},
    {"moving_interval", "s", Kind::Number, shortest::moving, 255, Whole, SETTINGS_MEMBER(Configuration, trk_maxinterval)},
    {"turn_interval", "s", Kind::Number, shortest::turn, 100, Whole, SETTINGS_MEMBER(Configuration, trk_mininterval)},
    {"turn_angle", "\u00b0", Kind::Number, 1, 180, Whole, SETTINGS_MEMBER(Configuration, trk_minangle)},
};
constexpr auto position = place(positionRows);
static_assert(report.size <= maxDraft && position.size <= maxDraft);

void narrowTracker(unsigned index, const void *draft, Limits &limits)
{
    constexpr unsigned gnss = position.at("use_gnss"), smart = position.at("smart"), slow = position.at("slow_speed");
    narrowPosition<position>(index, draft, limits);
    const bool moves = position.flag(gnss, draft), adapts = moves && position.flag(smart, draft);
    if (index == smart)
        limits.active = moves;
    else if (index == smart + 1 || index == smart + 2)
        limits.active = !adapts;
    else if (index > smart)
        limits.active = adapts;
    if (index == position.at("fast_speed"))
    {
        const float above = numberOf(position.fields[slow], draft) + 1;
        limits.min = above > limits.min ? above : limits.min;
    }
}

} // namespace

extern const Group trackerGroup = report.group(narrowReport);
extern const Group trackerPositionGroup = position.group(narrowTracker);

} // namespace fw::settings
