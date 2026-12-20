#pragma once

namespace fw::settings {

// Call once from setup(), before starting tasks. A false result disables
// saving, but edits remain available if the data mutex was created.
bool initialize();

// Serialize edits to the shared config and submission of its snapshot.
// A busy or paused save slot does not prevent edits to the live configuration.
// Check ownership before accessing config. Release before doing hardware I/O.
class Edit
{
public:
    Edit();
    ~Edit();

    Edit(const Edit &) = delete;
    Edit &operator=(const Edit &) = delete;

    explicit operator bool() const { return locked_; }
    void unlock();

    // Submit while holding the lock, release it, then wait for the result.
    // Consumes the edit even on failure. Keep the requesting task alive
    // until the call returns.
    bool save();

private:
    explicit Edit(bool wait);
    friend void service();
    bool locked_ = false;
};

// Save the current configuration to /default.cfg.
bool save();

// Run from loopTask only, at the start of each loop iteration.
// Skip this opportunity if another task is editing the configuration.
void service();

// Refuse new save requests until resume(). Pause only when no work is owed.
// Both operations succeed when persistence is unavailable.
bool pauseIfIdle();
bool resume();

} // namespace fw::settings
