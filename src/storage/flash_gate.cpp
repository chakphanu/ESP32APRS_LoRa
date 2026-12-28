#include "storage/flash_gate.h"
#include <atomic>
#include <cstdint>

namespace fw::storage {
namespace {

// The number of users, or claimed.
constexpr uint32_t claimed = UINT32_MAX;
std::atomic<uint32_t> users{0};

} // namespace

FlashUse::FlashUse(bool wanted) : held_(false)
{
    uint32_t now = users.load();
    while (wanted && !held_ && now != claimed)
        held_ = users.compare_exchange_weak(now, now + 1);
}

FlashUse::~FlashUse()
{
    if (held_)
        --users;
}

FlashClaim FlashClaim::take()
{
    FlashClaim claim;
    uint32_t nobody = 0;
    claim.held_ = users.compare_exchange_strong(nobody, claimed);
    return claim;
}

void FlashClaim::release()
{
    // Cleared first: after the store another task may use this object for its own claim.
    if (std::exchange(held_, false))
        users.store(0);
}

bool flashFormats() { return users.load() == claimed; }

} // namespace fw::storage
