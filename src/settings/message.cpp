#include "placed.h"
#include "settings/groups.h"
#include "intervals.h"
#include "config/factory_key.h"
#include <strings.h>

namespace fw::settings {
namespace {

constexpr Field rows[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, msg_enable)},
    {"message_call", nullptr, Kind::Text, 0, 0, Station, SETTINGS_MEMBER(Configuration, msg_mycall)},
    {"via_rf", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, msg_rf)},
#ifdef RF2
    {"via_rf2", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, msg_rf2)},
#endif
    {"via_inet", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(Configuration, msg_inet)},
    {"encrypt", nullptr, Kind::Flag, 0, 1, Whole | Drives, SETTINGS_MEMBER(Configuration, msg_encrypt)},
    {"aes_key", nullptr, Kind::Secret, 32, 32, HexDigits, SETTINGS_MEMBER(Configuration, msg_key)},
    {"retries", nullptr, Kind::Number, 0, 99, Whole, SETTINGS_MEMBER(Configuration, msg_retry)},
    {"ack_timeout", "s", Kind::Number, shortest::retry, 9999, Whole, SETTINGS_MEMBER(Configuration, msg_interval)},
    {"path", nullptr, Kind::Number, 0, 16, Whole, SETTINGS_MEMBER(Configuration, msg_path)},
};
constexpr auto table = place(rows);
static_assert(table.size <= maxDraft);

// Without a key an encrypted message cannot go out.
void narrow(unsigned index, const void *draft, Limits &limits)
{
    constexpr unsigned key = table.at("aes_key");
    if (index != key)
        return;
    limits.needed = table.flag(table.at("encrypt"), draft);
    size_t length;
    const char *text = textOf(table.fields[key], draft, length);
    limits.factory = length == sizeof(messages::factoryKey) - 1 && !strncasecmp(text, messages::factoryKey, length);
}

} // namespace

extern const Group messageGroup = table.group(narrow);

} // namespace fw::settings
