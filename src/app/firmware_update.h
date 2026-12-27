#pragma once

namespace fw {

// A firmware update takes minutes, and a restart in the middle breaks it. New
// settings on trial end with a restart, also by a timer. So only one of the two
// can run. Each side first takes its place and then looks at the other one. A
// restart by a message takes the place of an update, so that none begins before it.
enum class UpdateStart { Ok, Busy, OnTrial };
// Call endUpdate() if the update fails. Any task may call these.
UpdateStart beginUpdate();
void endUpdate();
bool updateRuns();

// Hold the same admission slot through sleep preparation and rollback.
class SleepClaim {
    bool held;
public:
    SleepClaim();
    ~SleepClaim();
    SleepClaim(const SleepClaim &) = delete;
    SleepClaim &operator=(const SleepClaim &) = delete;
    explicit operator bool() const { return held; }
};

} // namespace fw
