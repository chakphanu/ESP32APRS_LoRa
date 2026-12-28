#include "settings/groups.h"
#include "settings/placed.h"

namespace fw::settings {
namespace {

constexpr Field rows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, en_syslog)},
    {"server", nullptr, Kind::Text, 0, 0, Host, SETTINGS_MEMBER(Configuration, syslog_server)},
    {"port", nullptr, Kind::Number, 1, 65535, Whole, SETTINGS_MEMBER(Configuration, syslog_port)},
    // Error, warning, info, debug.
    {"level", nullptr, Kind::Number, 0, 3, Whole, SETTINGS_MEMBER(Configuration, syslog_level)},
    {"log_page", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, syslog_log_page)},
};
constexpr auto table = place(rows);
static_assert(table.size <= maxDraft);

void narrow(unsigned index, const void *draft, Limits &limits)
{
    limits.needed = index == table.at("server") && table.flag(0, draft);
}

} // namespace

extern const Group syslogGroup = table.group(narrow);

} // namespace fw::settings
