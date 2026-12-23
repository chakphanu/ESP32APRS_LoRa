#include "app/power_activity.h"
#include "power_activity_internal.h"
#include "config/standby_delay.h"
#include "millis_timer.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>

namespace fw::power {

namespace {

portMUX_TYPE activityMux = portMUX_INITIALIZER_UNLOCKED;
// The elapsed time decides: that is right across the wrap of millis(), and a deadline
// that passed weeks ago stays passed. The end also identifies the last activity.
MillisTimer standby;
unsigned long deadline = 0;
// A wake inbox is open only between A admission and restore commitment.
// The inbox never describes the lifecycle phase to other domains.
enum class WakeInbox : uint8_t { Closed, Open, Pending };
WakeInbox wakeInbox = WakeInbox::Closed;

class ActivityGuard
{
public:
    ActivityGuard() { portENTER_CRITICAL(&activityMux); }
    ~ActivityGuard() { portEXIT_CRITICAL(&activityMux); }
    ActivityGuard(const ActivityGuard &) = delete;
    ActivityGuard &operator=(const ActivityGuard &) = delete;
};

void requestWake()
{
    if (wakeInbox == WakeInbox::Open)
        wakeInbox = WakeInbox::Pending;
}

// Under the lock. Due after the time, not at it.
void arm(unsigned long now, unsigned long durationMs)
{
    standby.restart(now, durationMs + 1);
    deadline = now + durationMs;
}

} // namespace

void initActivity(unsigned long now, uint16_t standbySeconds)
{
    fw::settings::publishStandbyDelay(standbySeconds);
    const ActivityGuard guard;
    arm(now, standbySeconds * 1000UL);
    wakeInbox = WakeInbox::Closed;
}

void setStandbyDeadline(unsigned long replacement)
{
    const ActivityGuard guard;
    const uint32_t now = millis();
    const int32_t left = static_cast<int32_t>(replacement - now);
    standby.restart(now, left < 0 ? 0 : left + 1);
    deadline = replacement;
}

unsigned long standbyDeadline()
{
    const ActivityGuard guard;
    return deadline;
}

// Arduino millis() reads esp_timer_get_time(), which does not take a
// scheduler or application lock. Sample once after taking the activity
// lock to keep relative deadlines ordered with publication and restore.
void noteStandbyActivity()
{
    const ActivityGuard guard;
    arm(millis(), fw::settings::standbyDelayMs());
}

void noteStandbyActivity(unsigned long durationMs)
{
    const ActivityGuard guard;
    arm(millis(), durationMs);
}

void noteActivity()
{
    const ActivityGuard guard;
    arm(millis(), fw::settings::standbyDelayMs());
    requestWake();
}

void noteWakeActivity(unsigned long durationMs)
{
    const ActivityGuard guard;
    arm(millis(), durationMs);
    requestWake();
}

bool activityPending()
{
    const ActivityGuard guard;
    return wakeInbox == WakeInbox::Pending;
}

bool standbyDue()
{
    const ActivityGuard guard;
    return standby.due(millis());
}

bool tryParkA(unsigned long sleepMs)
{
    const ActivityGuard guard;
    const auto now = millis();
    if (!standby.due(now))
        return false;
    arm(now, sleepMs);
    wakeInbox = WakeInbox::Open;
    return true;
}

bool wakeDueA()
{
    const ActivityGuard guard;
    return standby.due(millis()) || wakeInbox == WakeInbox::Pending;
}

bool closeWakeA(bool forced)
{
    const ActivityGuard guard;
    if (!forced && !standby.due(millis()) && wakeInbox != WakeInbox::Pending)
        return false;
    wakeInbox = WakeInbox::Closed;
    return true;
}

bool shutdownActivityUnchanged(unsigned long expectedDeadline)
{
    const ActivityGuard guard;
    return deadline == expectedDeadline && wakeInbox != WakeInbox::Pending;
}

} // namespace fw::power
