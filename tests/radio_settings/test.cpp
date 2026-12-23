// Checks the src side of the radio settings hook: the poll copies the live
// configuration only after an edit completes, never while one is running,
// and takes the settings lock only when the generation changed.
#include "radio_hooks.h"
#include "app/statistics.h"
#include "config.h"
#include "config_persistence.h"
#include "radio/setup.h"
#include <radio_settings.h>
#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>

Configuration config;
statusType status;
static std::atomic<bool> chipsFollow{true};
bool fw::radio::chipsFollow() { return ::chipsFollow; }

bool saveConfiguration(const char *, const Configuration &) { return true; }
LoadResult loadConfiguration(const char *, Configuration &loaded)
{
    loaded.rf.mode = 7;
    return {true};
}

static fw::radio::RadioSettings copied; // of radio 1
static int applies = 0;
static void apply(const fw::radio::RadioSettings *settings)
{
    copied = settings[0];
    ++applies;
}

// One task edits two related fields while another polls without a pause. No
// copy may mix two edits, and the last edit must arrive.
static void editsWhilePolling(uint32_t &seen)
{
    std::atomic<bool> done{false};
    std::thread poll([&] {
        bool last = false;
        while (!last)
        {
            last = done;
            while (!radioReadSettings(&seen, apply))
                std::this_thread::yield();
            assert(copied.mode == 7 || copied.freqOffset == copied.mode * 1000);
        }
    });
    for (int i = 0; i < 20000; i++)
    {
        fw::settings::Edit edit;
        assert(edit);
        config.rf.mode = i % 5;
        config.rf.freq_offset = (i % 5) * 1000;
    }
    {
        fw::settings::Edit edit;
        config.rf.mode = 6;
        config.rf.freq_offset = 6000;
    }
    done = true;
    poll.join();
    assert(copied.mode == 6 && copied.freqOffset == 6000);
}

int main()
{
    assert(fw::settings::initialize());
    uint32_t seen = UINT32_MAX;
    config.rf.mode = 1;
    assert(radioReadSettings(&seen, apply) && applies == 1 && copied.mode == 1);
    // Unchanged generation: nothing to copy.
    assert(radioReadSettings(&seen, apply) && applies == 1);
    {
        // It takes no lock either: a reader on another task does not fail it,
        // and so its poll never makes that reader find the lock busy.
        fw::settings::Read read;
        assert(read);
        std::atomic<bool> result{false};
        std::thread poll([&] { result = radioReadSettings(&seen, apply); });
        poll.join();
        assert(result && applies == 1);
    }

    {
        fw::settings::Edit edit;
        assert(edit);
        config.rf.mode = 2;
        // An edit in progress on another task must not block the poll.
        std::atomic<bool> result{true};
        std::thread poll([&] { result = radioReadSettings(&seen, apply); });
        poll.join();
        assert(!result && applies == 1 && copied.mode == 1);
    }
    assert(radioReadSettings(&seen, apply) && applies == 2 && copied.mode == 2);
    assert(radioReadSettings(&seen, apply) && applies == 2);

    // A reload publishes its generation after the values.
    assert(fw::settings::reload() == fw::settings::ReloadResult::Loaded);
    assert(radioReadSettings(&seen, apply) && applies == 3 && copied.mode == 7);

    // Settings that are not in the chips stay unseen until they are.
    chipsFollow = false;
    {
        fw::settings::Edit edit;
        config.rf.mode = 3;
    }
    assert(!radioReadSettings(&seen, apply) && applies == 3 && copied.mode == 7);
    chipsFollow = true;
    assert(radioReadSettings(&seen, apply) && applies == 4 && copied.mode == 3);
    {
        fw::settings::Edit edit;
        config.rf.mode = 7;
    }

    editsWhilePolling(seen);

    radioNoteTxQueued(true);
    radioNoteTxQueued(true);
    radioNoteTxQueued(false);
    assert(status.txCount == 2 && status.dropCount == 1);
    puts("Radio settings hook passed");
    return 0;
}
