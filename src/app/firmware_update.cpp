#include "app/firmware_update.h"
#include "config_persistence.h"
#include <atomic>

namespace fw {
namespace {
enum class Owner : unsigned char { Idle, Update, Sleep };
std::atomic<Owner> owner{Owner::Idle};

bool acquire(Owner next)
{
    Owner idle = Owner::Idle;
    return owner.compare_exchange_strong(idle, next);
}
}

UpdateStart beginUpdate()
{
    if (!acquire(Owner::Update))
        return UpdateStart::Busy;
    if (!settings::savesLocked())
        return UpdateStart::Ok;
    endUpdate();
    return UpdateStart::OnTrial;
}

void endUpdate()
{
    Owner update = Owner::Update;
    owner.compare_exchange_strong(update, Owner::Idle);
}
bool updateRuns() { return owner.load() == Owner::Update; }

SleepClaim::SleepClaim() : held(acquire(Owner::Sleep)) {}
SleepClaim::~SleepClaim()
{
    if (held)
        owner = Owner::Idle;
}

} // namespace fw
