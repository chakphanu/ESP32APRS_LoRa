#include "core/features.h"
#include "core/table.h"
#include "settings/groups.h"
#include "display/present.h"
#include "pins.h"
#include "settings/placed.h"

// The device itself: its name, the login, the clock, the power, the log and the display.
namespace fw::settings {
namespace {

constexpr Field deviceRows[] = {
    {"host_name", nullptr, Kind::Text, 0, 0, Needed, SETTINGS_MEMBER(Configuration, host_name)},
    {"restart_every", "min", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(Configuration, reset_timeout)},
};
constexpr auto device = place(deviceRows);

// Without a name or a password everybody could log in.
constexpr Field loginRows[] = {
    {"web_user", nullptr, Kind::Text, 0, 0, Needed, SETTINGS_MEMBER(Configuration, http_username)},
    {"web_password", nullptr, Kind::Secret, 0, 0, Needed, SETTINGS_MEMBER(Configuration, http_password)},
};
constexpr auto login = place(loginRows);

// Which languages there are is known to the pages alone, see web/help.js.
constexpr Field webRows[] = {
    {"language", nullptr, Kind::Text, 0, 0, 0, SETTINGS_MEMBER(Configuration, web_language)},
};
constexpr auto web = place(webRows);

constexpr Field clockRows[] = {
    {"time_zone", "h", Kind::Number, -12, 14, 0, SETTINGS_MEMBER(Configuration, timeZone)},
    {"ntp_server", nullptr, Kind::Text, 0, 0, Needed | Host, SETTINGS_MEMBER(Configuration, ntp_host)},
};
constexpr auto clock = place(clockRows);

// The live side is one of the rows of Configuration::path.
constexpr uint16_t pathSize = sizeof(Configuration::path[0]);
constexpr Field pathRows[] = {
    {"own_path", nullptr, Kind::Text, 0, 0, 0, Store::Chars, 0, pathSize},
};

constexpr Field powerRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, pwr_en)},
    {"power_mode", nullptr, Kind::Number, 0, 2, Whole | Drives, SETTINGS_MEMBER(Configuration, pwr_mode)},
    {"sleep_time", "s", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(Configuration, pwr_sleep_interval)},
    {"standby_delay", "s", Kind::Number, 0, 65535, Whole, SETTINGS_MEMBER(Configuration, pwr_stanby_delay)},
    {"power_pin", nullptr, Kind::Number, -1, lastPin, Whole | Pin, SETTINGS_MEMBER(Configuration, pwr_gpio)},
    {"power_high", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, pwr_active)},
};
constexpr auto power = place(powerRows);

void narrowPower(unsigned index, const void *draft, Limits &limits)
{
    // Without a time the device would wake up at once, again and again.
    if (index == power.at("sleep_time") && power.flag(0, draft))
        limits.min = 1;
}

// What mode C waits for before it sleeps: ACTIVATE_WAITS.
constexpr Field waitFields[] = {
    {"wait_tracker", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 0, 1},
    {"wait_igate", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 1, 1},
    {"wait_digi", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 2, 1},
    {"wait_weather", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 3, 1},
    {"wait_telemetry", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 4, 1},
    {"wait_wifi", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 5, 1},
};
constexpr uint8_t waitBits[] = {ACTIVATE_TRACKER, ACTIVATE_IGATE, ACTIVATE_DIGI, ACTIVATE_WX, ACTIVATE_TELEMETRY, ACTIVATE_WIFI};
constexpr unsigned waitCount = sizeof(waitBits);
static_assert(waitCount == sizeof(waitFields) / sizeof(waitFields[0]));
constexpr uint8_t bitsOf(unsigned n) { return n ? waitBits[n - 1] | bitsOf(n - 1) : 0; }
static_assert(bitsOf(waitCount) == ACTIVATE_WAITS, "AT takes the bits that the page has");

void readWaits(const void *live, void *draft, unsigned)
{
    for (unsigned i = 0; i < waitCount; ++i)
        static_cast<bool *>(draft)[i] = *static_cast<const uint8_t *>(live) & waitBits[i];
}
void writeWaits(void *live, const void *draft, unsigned)
{
    uint8_t bits = 0;
    for (unsigned i = 0; i < waitCount; ++i)
        bits |= static_cast<const bool *>(draft)[i] ? waitBits[i] : 0;
    *static_cast<uint8_t *>(live) = bits;
}

constexpr Field logFields[] = {
    {"log_tracker", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 0, 1},
    {"log_igate", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 1, 1},
    {"log_digi", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 2, 1},
    {"log_weather", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 3, 1},
    {"log_flash", nullptr, Kind::Flag, 0, 1, Whole, Store::Bool, 4, 1},
};
constexpr uint16_t logBits[] = {LOG_TRACKER, LOG_IGATE, LOG_DIGI, LOG_WX, LOG_FLASH};
constexpr unsigned logCount = sizeof(logBits) / sizeof(logBits[0]);
static_assert(logCount == sizeof(logFields) / sizeof(logFields[0]));

void readLog(const void *live, void *draft, unsigned)
{
    for (unsigned i = 0; i < logCount; ++i)
        static_cast<bool *>(draft)[i] = *static_cast<const uint16_t *>(live) & logBits[i];
}
// A bit without a field stays as it is.
void writeLog(void *live, const void *draft, unsigned)
{
    uint16_t &log = *static_cast<uint16_t *>(live);
    for (unsigned i = 0; i < logCount; ++i)
        log = static_cast<const bool *>(draft)[i] ? log | logBits[i] : log & ~logBits[i];
}

constexpr Field allDisplayRows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, oled_enable)},
    {"flip", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, disp_flip)},
    fw::table::from<Field>(fw::display::st7735),
    {"brightness", nullptr, Kind::Number, 0, 255, Whole, SETTINGS_MEMBER(Configuration, disp_brightness)},
    fw::table::from<Field>(true),
    {"off_after", "s", Kind::Number, 0, 3600, Whole, SETTINGS_MEMBER(Configuration, oled_timeout)},
    {"popup_time", "s", Kind::Number, 0, 60, Whole, SETTINGS_MEMBER(Configuration, dispDelay)},
    {"popup_distance", "km", Kind::Number, 0, 20000, Whole, SETTINGS_MEMBER(Configuration, filterDistant)},
    {"show_sent", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, tx_display)},
    {"show_heard", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, rx_display)},
    {"show_radio", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, dispRF)},
    {"show_inet", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, dispINET)},
    {"head_up", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, h_up)},
};
constexpr auto displayRows = fw::table::kept<allDisplayRows>();
constexpr auto display = place(displayRows);

} // namespace

extern const Group deviceGroup = device.group();
extern const Group loginGroup = login.group();
extern const Group webGroup = web.group();
extern const Group clockGroup = clock.group();
extern const Group ownPathGroup{pathRows, 1, pathSize};
extern const Group powerGroup = power.group(narrowPower);
extern const Group waitGroup{waitFields, waitCount, waitCount, nullptr, readWaits, writeWaits};
extern const Group logGroup{logFields, logCount, logCount, nullptr, readLog, writeLog};
extern const Group displayGroup = display.group();

} // namespace fw::settings
