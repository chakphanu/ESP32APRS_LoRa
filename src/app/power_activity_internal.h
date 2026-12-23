#pragma once

namespace fw::power {

// Owner-only admission operations. All compare/commit work is serialized
// with producers. The caller performs hardware and task operations afterward.
// Each one reads the clock under that lock: activity of another task must not
// be newer than the time it is compared with.
bool standbyDue();
bool tryParkA(unsigned long sleepMs);
bool wakeDueA();
bool closeWakeA(bool forced);
// Final manual shutdown admission check, including pending Mode A wake.
bool shutdownActivityUnchanged(unsigned long expectedDeadline);

} // namespace fw::power
