#include "settings/groups.h"
#include "config.h"

namespace fw::settings {
namespace {

constexpr size_t start = offsetof(Configuration, aprs_port);

constexpr Field fields[] = {
    {"server", nullptr, Kind::Text, 0, 0, true, false, Store::Chars,
     offsetof(Configuration, igate_host) - start, sizeof(Configuration::igate_host)},
    {"port", nullptr, Kind::Number, 1, 65535, true, false, Store::U16, 0, sizeof(Configuration::aprs_port)},
};
constexpr size_t draftSize = fields[0].offset + fields[0].size;
static_assert(offsetof(Configuration, igate_host) > start && draftSize <= maxDraft);

} // namespace

extern const Group serverGroup{fields, sizeof(fields) / sizeof(fields[0]), draftSize, nullptr};

} // namespace fw::settings
