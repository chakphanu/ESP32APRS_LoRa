#pragma once

namespace fw::power {

// Owner-only admission operations. All compare/commit work is serialized
// with producers. The caller performs hardware and task operations afterward.
bool standbyDue(unsigned long now);
bool tryParkA(unsigned long sleepMs);
bool wakeDueA(unsigned long now);
bool closeWakeA(unsigned long now, bool forced);
// Final manual shutdown admission check, including pending Mode A wake.
bool shutdownActivityUnchanged(unsigned long expectedDeadline);

} // namespace fw::power
