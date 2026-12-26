#pragma once

#include <atomic>
#include <stdint.h>

struct Config_Struct;

namespace fw::settings {

// Call once from setup(), before starting tasks. A false result disables
// saving, but edits remain available if the data mutex was created.
enum class Start : uint8_t
{
    Saved, // The live settings are the ones of the file.
    // They are not: the first service() saves them, so a start that fails leaves the old
    // file alone. If that save fails, the next start converts the file again.
    Converted,
    // The file could not be loaded but may be good. Every save fails until a restart.
    KeepFile,
};
bool initialize(Start start = Start::Saved);
// For the boot button, whose factory settings are only for the RAM: the save of a
// conversion does not follow. The next start converts the old file again.
void dropOwedSave();

// LoadResult::lowered of the last load. The owner is told until the next one.
inline std::atomic<uint8_t> loweredDrives{0};

// False only when the data mutex could not be created during setup.
// No Edit can succeed in that case, so read-only boot settings remain usable.
bool editsAvailable();

// Changes whenever an Edit or a reload may have written the live
// configuration: when an Edit starts and when a reload has finished. An
// unchanged value means there is nothing new to copy and needs no lock. To
// copy the configuration, hold an Edit or a Read and store the value read
// under it; an edit in progress then keeps the values different.
uint32_t generation();

enum class ReloadResult { Loaded, Busy, Failed };

// Reload /default.cfg (including backend recovery) when no save is owed.
// A concurrent edit rejects publication and preserves the live configuration.
ReloadResult reload();

// Serialize edits to the shared config and submission of its snapshot.
// A busy or paused save slot does not prevent edits to the live configuration.
// Check ownership before accessing config. Release before doing hardware I/O.
enum class Copy : uint8_t;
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
    bool write(bool trial);
    explicit Edit(bool wait);
    friend void service();
    friend void dropOwedSave();
    friend bool save();
    friend bool pauseIfIdle();
    friend bool lockIfSaved();
    friend bool settingsUntouched();
    friend bool copySettings(Copy to);
    friend bool saveAndUnlock();
    friend bool resume();
    friend ReloadResult reload();
    friend class Read;
    bool locked_ = false;
    bool publishesSettings_ = false;
    uint16_t initialStandbySeconds_ = 0;
};

// Read without publishing an edit. Existing readers try once. AT commands
// wait as they did before, then release the guard before performing I/O.
class Read
{
public:
    enum class Mode { Try, Wait };
    Read() = default;
    explicit Read(Mode mode) : lock_(mode == Mode::Wait) {}
    explicit operator bool() const { return static_cast<bool>(lock_); }
    void unlock() { lock_.unlock(); }

private:
    Edit lock_{false};
};

// Save the current configuration to /default.cfg.
bool save();

// Only loopTask claims work. Service at the start of each loop iteration
// and skip this opportunity if another task is editing the configuration.
void service();

// Refuse new save requests until resume(). Pause only when no work is owed.
// Both operations succeed when persistence is unavailable.
bool pauseIfIdle();
bool resume();

// Refuse saves from now on, so that a restart brings back the settings that are
// in use now. False, and nothing changes, if the saved file is not the same as
// the live settings: somebody has edited them without a save, the last save
// failed, or one is on its way. Edits of the live settings still work, and so
// does a pause for a restart or for sleep.
bool lockIfSaved();
void unlockSaves();
// Tells whether saves are refused. While a Pause holds, this cannot begin.
bool savesLocked();
// Whether the live settings are still the saved ones.
bool settingsUntouched();
// Copies of the live settings. Batch: from before some changes that belong together.
// Old: from before a trial. Trial: those on trial, for saveAndUnlock(), which saves
// them without the later edits. Unlocking drops the last two. The functions for copies
// and the lock are for one task at a time.
enum class Copy : uint8_t { Batch, Old, Trial };
// Replaces an earlier copy, which needs no memory. False without memory.
bool copySettings(Copy to);
void moveCopy(Copy from, Copy to);
void dropCopy(Copy copy);
// Makes the copy live again. Does nothing if there is none.
void restoreSettings(Copy from);
// The same, unless the change since the copy is good. Nobody can edit or save the
// settings in between. good must not lock them.
bool keepOrRestore(Copy before, bool (*good)(const Config_Struct &before, const Config_Struct &now, void *context), void *context);
// False, and saves stay locked, if that fails.
bool saveAndUnlock();

// For a restart from a timer, when the task that should do it hangs. False
// while the settings are being written. After true nobody writes them until the
// restart. Never waits, and needs no lock.
bool stopWrites();

// Pause for a reversible transition and resume on every exit from its scope.
class Pause
{
public:
    Pause() : paused_(pauseIfIdle()) {}
    ~Pause()
    {
        if (paused_)
            resume();
    }

    Pause(const Pause &) = delete;
    Pause &operator=(const Pause &) = delete;
    explicit operator bool() const { return paused_; }

private:
    bool paused_;
};

// Wait for an outstanding save result, yielding to the requester and
// servicing work when called by loopTask. For irreversible shutdown only.
// Do not hold Edit or another Pause when calling this function.
void pauseForShutdown();

} // namespace fw::settings
