#include "RadioHooks.h"
#include "app/statistics.h"
#include "config.h"
#include "config_persistence.h"

extern Configuration config;

void radioNoteTxQueued(bool queued)
{
    if (queued)
        status.txCount++;
    else
        status.dropCount++;
}

bool radioReadSettings(uint64_t *seen, void (*apply)(const Config_Struct &settings))
{
    // Try-lock: the radio poll must not wait for a Web or AT edit.
    fw::settings::Read read;
    if (!read)
        return false;
    const uint64_t generation = fw::settings::generation();
    if (generation != *seen)
    {
        apply(config);
        *seen = generation;
    }
    return true;
}
