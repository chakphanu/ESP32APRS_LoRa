#pragma once

#include <stdint.h>

namespace fw::power {

// Initialize before starting producers. The settings owner publishes the
// scalar thereafter when the live standby delay changes.
void initActivity(unsigned long now, uint16_t standbySeconds);

// Replace the deadline, including when the replacement is earlier.
void setStandbyDeadline(unsigned long deadline);
unsigned long standbyDeadline();
// Sample the clock at publication so a preempted producer cannot replace
// a newly restored deadline using an older timestamp.
void noteStandbyActivity();
void noteStandbyActivity(unsigned long durationMs);

// Radio/button activity also requests wake while A is accepting requests.
void noteActivity();
void noteWakeActivity(unsigned long durationMs);
bool activityPending();

// Owner-only display query derived from the lifecycle machine.
bool isPowerSaving();

} // namespace fw::power
