#include "radio_hooks.h"
#include "app/statistics.h"
#include "chip_settings.h"
#include "core/features.h"
#include "config.h"
#include "config_persistence.h"
#include "setup.h"

extern Configuration config;

void radioNoteTxQueued(bool queued)
{
    if (queued)
        status.txCount++;
    else
        status.dropCount++;
}

bool radioReadSettings(uint32_t *seen, void (*apply)(const fw::radio::RadioSettings *settings))
{
    // The poll asks every 10 ms. Taking the lock each time would make the
    // try-locks of other tasks fail now and then.
    if (fw::settings::generation() == *seen)
        return true;
    // Try-lock: the radio poll must not wait for a Web or AT edit.
    fw::settings::Read read;
    if (!read)
        return false;
    // New settings do not fit to the chip before its setup. Until then a frame is
    // received and sent with the old ones.
    if (!fw::radio::chipsFollow())
        return false;
    // Read again under the lock: this is the generation of the copy.
    *seen = fw::settings::generation();
    fw::radio::RadioSettings wanted[fw::feature::radios];
    for (uint8_t channel = 1; channel <= fw::feature::radios; ++channel)
        wanted[channel - 1] = fw::radio::chipSettings(config, channel);
    apply(wanted);
    return true;
}
