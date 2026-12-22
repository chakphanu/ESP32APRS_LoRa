// Checks the src side of the radio settings hook: the poll copies the live
// configuration only after an edit completes, never while one is running,
// and only when the settings generation changed.
#include "RadioHooks.h"
#include "app/statistics.h"
#include "config.h"
#include "config_persistence.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>

Configuration config;
statusType status;

bool saveConfiguration(const char *, const Configuration &) { return true; }
bool loadConfiguration(const char *, Configuration &) { return true; }

static Configuration copied;
static int applies = 0;
static void apply(const Config_Struct &settings)
{
    copied = settings;
    ++applies;
}

int main()
{
    assert(fw::settings::initialize());
    uint64_t seen = UINT64_MAX;
    config.rf_mode = 1;
    assert(radioReadSettings(&seen, apply) && applies == 1 && copied.rf_mode == 1);
    // Unchanged generation: nothing to copy.
    assert(radioReadSettings(&seen, apply) && applies == 1);

    {
        fw::settings::Edit edit;
        assert(edit);
        config.rf_mode = 2;
        // An edit in progress on another task must not block the poll.
        std::atomic<bool> result{true};
        std::thread poll([&] { result = radioReadSettings(&seen, apply); });
        poll.join();
        assert(!result && applies == 1 && copied.rf_mode == 1);
    }
    assert(radioReadSettings(&seen, apply) && applies == 2 && copied.rf_mode == 2);
    assert(radioReadSettings(&seen, apply) && applies == 2);

    radioNoteTxQueued(true);
    radioNoteTxQueued(true);
    radioNoteTxQueued(false);
    assert(status.txCount == 2 && status.dropCount == 1);
    puts("Radio settings hook passed");
    return 0;
}
