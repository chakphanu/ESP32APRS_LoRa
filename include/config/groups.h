#pragma once

#include "settings/schema.h"

struct Config_Struct;

// Where the groups of include/settings/groups.h are in the configuration.
namespace fw::settings {

struct LiveGroup
{
    const char *key;
    const Group &group;
    uint16_t offset;      // of the live side in the configuration
    uint8_t rows = 0;     // 0 is not a list
    uint16_t rowSize = 0; // 0: the group knows where each row is
};

struct LiveGroups
{
    const LiveGroup *first, *last;
    const LiveGroup *begin() const { return first; }
    const LiveGroup *end() const { return last; }
};
LiveGroups liveGroups();

// Whether the text at this byte offset in Configuration is a server name.
bool isHostField(size_t offset);

// Whether the board has wired what this field stands for; see config/wiring.h.
bool isWired(const LiveGroup &in, unsigned index, unsigned row);

struct Refused
{
    const LiveGroup &in;
    uint8_t row; // from 0
    const Field &field;
    Issue issue;
};

// Calls found for each setting that the web pages would refuse. It changes nothing, and
// a value that is not in use now does not count. Hold a Read, or call it before the tasks.
unsigned checkSettings(const Config_Struct &config, void (*found)(const Refused &));

// The same for a change from before to now. It counts only what the change has caused:
// a value that it set, or one that was not refused before. found gets the context.
unsigned checkChange(const Config_Struct &before, const Config_Struct &now, void (*found)(const Refused &, void *context),
                     void *context);

// Looks at each value that differs for itself: its form, and the widest range that a page
// takes. A good text gets the form that the page would store, such as a call sign in
// upper case. False if the page would refuse a value.
bool takeForm(const Config_Struct &before, Config_Struct &now);

} // namespace fw::settings
