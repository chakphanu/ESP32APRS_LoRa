#include "setup.h"
#include <atomic>

namespace fw::radio {

// One bit for each channel.
static std::atomic<uint8_t> waiting{0}, running{0};

static uint8_t bit(uint8_t channel) { return 1u << (channel - 1); }

void requestSetup(uint8_t channel) { waiting |= bit(channel); }
bool setupWaiting(uint8_t channel) { return waiting & bit(channel); }
bool setupWaiting() { return waiting; }

bool setupPending(uint8_t channel)
{
    // In this order: beginSetup() sets the second before it clears the first.
    return setupWaiting(channel) || running & bit(channel);
}

void beginSetup(uint8_t channel)
{
    running |= bit(channel);
    waiting &= ~bit(channel);
}

void endSetup(uint8_t channel) { running &= ~bit(channel); }

} // namespace fw::radio
