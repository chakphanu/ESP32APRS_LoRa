#include "core/features.h"
#include "core/table.h"
#include "placed.h"
#include "settings/groups.h"
#include "intervals.h"

namespace fw::settings {
namespace {

constexpr Field stationRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, digi_en)},
    {"backup", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, digi_auto)},
    {"callsign", nullptr, Kind::Text, 0, 0, Call | Drives, SETTINGS_MEMBER(Configuration, digi_mycall)},
    {"ssid", nullptr, Kind::Number, 0, 15, Whole | Ssid, SETTINGS_MEMBER(Configuration, digi_ssid)},
    {"repeat_delay", "ms", Kind::Number, 0, 10000, Whole, SETTINGS_MEMBER(Configuration, digi_delay)},
};
constexpr auto station = place(stationRows);

constexpr Field allBeaconRows[] = {
    {"beacon", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, digi_bcn)},
    {"interval", "s", Kind::Number, shortest::beacon, 65535, Whole, SETTINGS_MEMBER(Configuration, digi_interval)},
    {"symbol", nullptr, Kind::Text, 0, 0, Symbol, SETTINGS_MEMBER(Configuration, digi_symbol)},
    {"path", nullptr, Kind::Number, 0, 16, Whole, SETTINGS_MEMBER(Configuration, digi_path)},
    {"comment", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, digi_comment)},
    {"phg", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, digi_phg)},
    {"timestamp", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, digi_timestamp)},
    {"use_gnss", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, digi_gps)},
    {"latitude", "\u00b0", Kind::Number, -90, 90, 0, SETTINGS_MEMBER(Configuration, digi_lat)},
    {"longitude", "\u00b0", Kind::Number, -180, 180, 0, SETTINGS_MEMBER(Configuration, digi_lon)},
    {"altitude", "m", Kind::Number, 0, 10000, 0, SETTINGS_MEMBER(Configuration, digi_alt)},
    {"via_rf", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, digi_loc2rf)},
    fw::table::from<Field>(fw::feature::rf2),
    {"via_rf2", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, digi_loc2rf2)},
    fw::table::from<Field>(true),
    {"via_inet", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, digi_loc2inet)},
    {"status", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, digi_status)},
    {"status_interval", "s", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(Configuration, digi_sts_interval)},
    {"telemetry_every", nullptr, Kind::Number, 0, 255, Whole, SETTINGS_MEMBER(Configuration, digi_tlm_interval)},
};
constexpr auto beaconRows = fw::table::kept<allBeaconRows>();
constexpr auto beacon = place(beaconRows);
static_assert(station.size <= maxDraft && beacon.size <= maxDraft);

} // namespace

extern const Group digiGroup = station.group();
extern const Group digiBeaconGroup = beacon.group(narrowPosition<beacon>);

} // namespace fw::settings
