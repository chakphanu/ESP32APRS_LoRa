#include "config_persistence.h"
#include "config/standby_delay.h"
#include "config.h"
#include "save_slot.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <atomic>
#include <functional>
#include <type_traits>

using namespace fw::settings;

static_assert(!std::is_copy_constructible<Edit>::value);
static_assert(!std::is_copy_assignable<Edit>::value);
static_assert(!std::is_move_constructible<Edit>::value);
static_assert(!std::is_move_assignable<Edit>::value);
static_assert(!std::is_copy_constructible<Read>::value);
static_assert(!std::is_copy_assignable<Read>::value);
static_assert(!std::is_move_constructible<Read>::value);
static_assert(!std::is_move_assignable<Read>::value);
static_assert(!std::is_copy_constructible<Pause>::value);
static_assert(!std::is_copy_assignable<Pause>::value);
static_assert(!std::is_move_constructible<Pause>::value);
static_assert(!std::is_move_assignable<Pause>::value);

Configuration config;

static std::thread::id loopTask;
static unsigned writes = 0;
static std::function<bool(const Configuration &)> writeBackend;
static std::function<bool(Configuration &)> readBackend;
static bool readConverts = false;

bool saveConfiguration(const char *filename, const Configuration &snapshot)
{
    assert(strcmp(filename, "/default.cfg") == 0);
    assert(&snapshot != &config);
    assert(std::this_thread::get_id() == loopTask);
    assert(!mock::ownsDataLock);
    ++writes;
    assert(writeBackend);
    return writeBackend(snapshot);
}

LoadResult loadConfiguration(const char *filename, Configuration &candidate)
{
    assert(strcmp(filename, "/default.cfg") == 0);
    assert(&candidate != &config && !mock::ownsDataLock);
    assert(readBackend);
    return {readBackend(candidate), readConverts};
}

static void setRevision(unsigned revision)
{
    config.tx_timeslot = revision;
    config.wifi_sta[2].enable = revision % 2 == 0;
    strcpy(config.wifi_sta[2].wifi_ssid, revision % 2 == 0 ? "Long-network-name" : "B");
    strcpy(config.trk_comment, revision % 2 == 0 ? "Long tracker comment" : "B");
}

static void assertRevision(const Configuration &snapshot, unsigned revision)
{
    assert(snapshot.tx_timeslot == revision);
    assert(snapshot.wifi_sta[2].enable == (revision % 2 == 0));
    assert(strcmp(snapshot.wifi_sta[2].wifi_ssid, revision % 2 == 0 ? "Long-network-name" : "B") == 0);
    assert(strcmp(snapshot.trk_comment, revision % 2 == 0 ? "Long tracker comment" : "B") == 0);
}

struct Producer
{
    std::atomic<bool> finished{false};
    std::atomic<bool> result{false};
    std::thread thread;

    explicit Producer(unsigned revision) : thread([this, revision] {
        Edit edit;
        assert(edit);
        setRevision(revision);
        result = edit.save();
        assert(!edit);
        finished = true;
    })
    {
    }

    void join(bool expected)
    {
        thread.join();
        assert(finished && result == expected);
    }
};

static void setWrite(unsigned revision, bool result)
{
    writeBackend = [=](const Configuration &snapshot) {
        assertRevision(snapshot, revision);
        return result;
    };
}

static void testLoopSavesDirectly()
{
    unsigned before = writes;
    {
        Edit edit;
        assert(edit);
        setRevision(100);
        setWrite(100, true);
        assert(edit.save());
        assert(!edit);
        assert(!edit.save());
        edit.unlock();
    }
    assert(writes == before + 1);

    // A failed write must be returned to the caller.
    setWrite(100, false);
    assert(!save());
    assert(writes == before + 2);
    service();
    assert(writes == before + 2);

    {
        Edit edit;
        assert(edit);
        setRevision(101);
        edit.unlock();
        edit.unlock();
        assert(!edit && !edit.save());
    }
    setWrite(101, true);
    assert(save());
    assert(writes == before + 3);
}

// Hold an edit until the service opportunity has passed. A synchronously
// blocking service would deadlock this caller, caught by the test timeout.
struct EditHolder
{
    std::mutex mutex;
    std::condition_variable changed;
    bool holding = false;
    bool release = false;
    std::thread thread;

    EditHolder() : thread([this] {
        Edit edit;
        assert(edit);
        std::unique_lock<std::mutex> lock(mutex);
        holding = true;
        changed.notify_all();
        changed.wait(lock, [&] { return release; });
    })
    {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [&] { return holding; });
    }

    void join()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            release = true;
            changed.notify_all();
        }
        thread.join();
    }
};

static void testIdleContention()
{
    const unsigned before = writes;
    EditHolder holder;
    service();
    {
        const Read read;
        assert(!read);
    }
    assert(writes == before);
    const uint32_t watched = generation();
    std::thread query([] {
        Read read(Read::Mode::Wait);
        assert(read && mock::ownsDataLock);
        read.unlock();
        assert(!mock::ownsDataLock);
    });
    {
        std::unique_lock<std::mutex> lock(mock::dataMutex->mutex);
        mock::dataMutex->changed.wait(lock, [] { return mock::dataMutex->infiniteWaiting; });
    }
    holder.join();
    query.join();
    assert(generation() == watched);
}

static void testPublishedStandby()
{
    assert(standbyDelayMs() == config.pwr_stanby_delay * 1000UL);
    {
        Edit edit;
        assert(edit);
        config.pwr_stanby_delay = 9999;
        assert(standbyDelayMs() != 9999000UL);
        edit.unlock();
        assert(standbyDelayMs() == 9999000UL);
    }
    {
        Edit edit;
        assert(edit);
        config.pwr_stanby_delay = 0;
        writeBackend = [](const Configuration &snapshot) {
            assert(snapshot.pwr_stanby_delay == 0);
            assert(standbyDelayMs() == 0);
            return false;
        };
        assert(!edit.save());
        assert(standbyDelayMs() == 0);
    }
    // A producer that runs while an edit is held can still use the last
    // published scalar, even when saving is paused or has failed.
    {
        Edit edit;
        assert(edit);
        config.pwr_stanby_delay = 60;
        std::thread reader([] { assert(standbyDelayMs() == 0); });
        reader.join();
    }
    assert(standbyDelayMs() == 60000);
    const Pause pause;
    assert(pause);
    {
        Edit edit;
        assert(edit);
        config.pwr_stanby_delay = 12;
        assert(!edit.save());
    }
    assert(standbyDelayMs() == 12000);
}

static void testReadGeneration()
{
    {
        Edit edit;
        assert(edit);
        config.tx_timeslot = 800;
    }
    readBackend = [](Configuration &candidate) {
        const uint32_t watched = generation();
        const Read read(Read::Mode::Wait);
        assert(read && config.tx_timeslot == 800 && generation() == watched);
        candidate.tx_timeslot = 801;
        candidate.pwr_stanby_delay = 8;
        return true;
    };
    assert(reload() == ReloadResult::Loaded);
    assert(standbyDelayMs() == 8000);
    {
        const Read read;
        assert(read && config.tx_timeslot == 801);
    }

    // A genuine concurrent edit must still reject publication.
    readBackend = [](Configuration &candidate) {
        Edit edit;
        assert(edit);
        config.tx_timeslot = 802;
        config.pwr_stanby_delay = 30;
        candidate.tx_timeslot = 803;
        candidate.pwr_stanby_delay = 11;
        return true;
    };
    assert(reload() == ReloadResult::Busy);
    assert(standbyDelayMs() == 30000);
    {
        const Read read;
        assert(read && config.tx_timeslot == 802);
    }
    readBackend = {};
}

static void testPendingContention()
{
    const unsigned before = writes;
    Producer producer(150);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    EditHolder holder;
    service();
    assert(writes == before && !producer.finished);
    holder.join();

    setWrite(150, true);
    service();
    producer.join(true);
    assert(writes == before + 1);
}

static void testWorkerSaveFunction()
{
    const unsigned before = writes;
    {
        Edit edit;
        assert(edit);
        setRevision(160);
    }
    bool saved = false;
    std::thread producer([&] { saved = save(); });
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);

    // loopTask must refuse its own save while the worker owns the slot.
    assert(!save());
    assert(writes == before);
    setWrite(160, true);
    service();
    producer.join();
    assert(saved && writes == before + 1);
}

static void testSnapshotAndSecondProducer()
{
    const unsigned before = writes;
    Producer first(200);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    assert(!first.finished && !pauseIfIdle());

    // A non-loop task cannot take over the file writer.
    std::thread incorrectReceiver(service);
    incorrectReceiver.join();
    assert(writes == before && !first.finished);

    Producer rejectedBeforeClaim(201);
    rejectedBeforeClaim.join(false);

    writeBackend = [&](const Configuration &snapshot) {
        assertRevision(snapshot, 200);
        assert(!pauseIfIdle());
        Producer rejectedDuringWrite(203);
        rejectedDuringWrite.join(false);
        assertRevision(snapshot, 200);
        assertRevision(config, 203);
        assert(!first.finished);
        return true;
    };
    mock::set(&StaticSemaphore_t::deferSignal, true);
    service();
    mock::waitFor(&StaticSemaphore_t::signalReceived);
    assert(!first.finished && !pauseIfIdle());

    Producer rejectedBeforeCollection(204);
    rejectedBeforeCollection.join(false);
    mock::set(&StaticSemaphore_t::deferSignal, false);
    first.join(true);
    assert(writes == before + 1);

    writeBackend = {};
    service();
    assert(writes == before + 1);
}

static void testTimeoutBeforeClaim()
{
    const unsigned before = writes;
    Producer producer(301);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    mock::expire();
    producer.join(false);
    service();
    assert(writes == before);

    setWrite(302, true);
    Producer retry(302);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    assert(!retry.finished);
    service();
    retry.join(true);
    assert(writes == before + 1);
}

static void testTimeoutWhileWriting(bool saved)
{
    const unsigned before = writes;
    Producer producer(400);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    writeBackend = [&](const Configuration &snapshot) {
        assertRevision(snapshot, 400);
        mock::expire();
        mock::waitFor(&StaticSemaphore_t::infiniteWaiting);
        assert(!producer.finished && !pauseIfIdle());
        return saved;
    };
    service();
    producer.join(saved);
    assert(writes == before + 1);
}

static void testTimeoutRacesWithCompletion(bool saved)
{
    const unsigned before = writes;
    Producer producer(501);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    mock::expire(true);
    mock::waitFor(&StaticSemaphore_t::expired);

    // The timed take has failed, but the task has not entered cancel yet.
    setWrite(501, saved);
    service();
    assert(!producer.finished && !pauseIfIdle());
    mock::set(&StaticSemaphore_t::deferTimeout, false);
    producer.join(saved);
    assert(writes == before + 1);

    // A stale token would make the next pending call return prematurely.
    Producer next(502);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    assert(!next.finished);
    mock::expire();
    next.join(false);
    service();
    assert(writes == before + 1);

    setWrite(503, true);
    Producer retry(503);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    service();
    retry.join(true);
    assert(writes == before + 2);
}

static void testPauseAndResume()
{
    const unsigned before = writes;
    assert(pauseIfIdle());
    assert(!pauseIfIdle());
    Producer rejected(600);
    rejected.join(false);

    {
        Edit edit;
        assert(edit);
        setRevision(601);
        assert(!edit.save());
    }
    assert(!save());
    service();
    assert(writes == before);
    assert(resume());
    assert(!resume());

    setWrite(601, true);
    assert(save());
    assert(writes == before + 1);
}

static void testPauseGuard()
{
    const unsigned before = writes;
    Producer producer(610);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    assert(reload() == ReloadResult::Busy);
    {
        const Pause pause;
        assert(!pause);
    }
    setWrite(610, true);
    service();
    producer.join(true);

    {
        const Pause pause;
        assert(pause);
        {
            const Pause nested;
            assert(!nested);
        }
        Producer rejected(611);
        rejected.join(false);
        assert(!save());
    }
    setWrite(611, true);
    assert(save());
    assert(writes == before + 2);
}

struct Restarted {};
static volatile bool systemRebootPending = false;

static void log_e(const char *, const char * = nullptr) {}
static void delay(unsigned ms)
{
    assert(!mock::ownsDataLock && ms == 200);
}
static bool noted; // The next start can tell the reason.
static void noteRestart(const char *reason) { noted = !std::strcmp(reason, "test"); }
static void esp_restart()
{
    assert(noted);
    assert(systemRebootPending && !mock::ownsDataLock);
    throw Restarted{};
}

// The radios rest at once here; tests/restart lets them wait.
enum class RadioRest { Asleep };
enum class RestAnswer { Resting };
static RestAnswer APRS_rest(RadioRest)
{
    assert(systemRebootPending && !mock::ownsDataLock);
    return RestAnswer::Resting;
}
static void APRS_resume() {}
static constexpr int ESP_OK = 0;
static int esp_task_wdt_status(void *) { return -1; }
static void esp_task_wdt_reset() {}
unsigned long millis() { return 0; }

#include "restart.inc"

static void invokeRestart()
{
    try
    {
        systemRestart("test");
        assert(false);
    }
    catch (const Restarted &)
    {
    }
}

static void testRestartWhilePending(bool fromLoop)
{
    const unsigned before = writes;
    Producer producer(700);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    setWrite(700, true);
    mock::delayed = false;
    systemRebootPending = false;
    if (fromLoop)
    {
        invokeRestart();
    }
    else
    {
        std::atomic<bool> restarted{false};
        std::thread restarting([&] {
            invokeRestart();
            restarted = true;
        });
        while (!mock::delayed && !restarted)
            std::this_thread::yield();
        assert(!restarted && mock::delayed);
        while (!restarted)
        {
            service();
            std::this_thread::yield();
        }
        restarting.join();
    }

    assert(writes == before + 1);
    producer.join(true);
    assert(!save());
    assert(resume());
}

static void testRestartWhilePaused()
{
    mock::delayed = false;
    systemRebootPending = false;
    std::atomic<bool> restarted{false};
    std::thread restarting;
    {
        const Pause pause;
        assert(pause);
        restarting = std::thread([&] {
            invokeRestart();
            restarted = true;
        });
        while (!mock::delayed && !restarted)
            std::this_thread::yield();
        assert(!restarted && mock::delayed);
    }
    restarting.join();
    assert(restarted);
    assert(!save());
    assert(resume());
}

// Changes that belong together are taken or undone as one.
static void testCopies()
{
    setRevision(210);
    assert(copySettings(Copy::Batch));
    setRevision(211);
    static bool asked;
    asked = false;
    const auto answer = [](bool good) {
        return keepOrRestore(Copy::Batch, [](const Configuration &before, const Configuration &now, void *context) {
            assertRevision(before, 210);
            assertRevision(now, 211);
            asked = true;
            return *static_cast<bool *>(context);
        }, &good);
    };
    assert(answer(true) && asked);
    assertRevision(config, 211);
    const uint32_t watched = generation();
    assert(!answer(false));
    assertRevision(config, 210);
    assert(generation() != watched);

    // From a batch to the old settings of a trial. The end of the trial drops them.
    moveCopy(Copy::Batch, Copy::Old);
    setRevision(212);
    restoreSettings(Copy::Batch);
    assertRevision(config, 212);
    restoreSettings(Copy::Old);
    assertRevision(config, 210);
    unlockSaves();
    setRevision(202);
    restoreSettings(Copy::Old);
    assertRevision(config, 202);
    // Without a copy there is nothing to compare or to undo.
    asked = false;
    assert(keepOrRestore(Copy::Batch, [](const Configuration &, const Configuration &, void *) { return !(asked = true); }, nullptr) && !asked);
}

// Settings that a restart would change must not be locked in, and nothing may
// be written while they are locked.
static void testLockedSaves()
{
    setWrite(200, true);
    {
        Edit edit;
        setRevision(200);
        assert(edit.save());
    }
    unsigned before = writes;
    assert(!savesLocked());
    {
        const Pause pause; // As for a delete of the saved file.
        assert(pause && !lockIfSaved() && !savesLocked());
    }
    assert(lockIfSaved() && savesLocked());
    assert(!save() && writes == before);
    // saveAndUnlock() writes what was captured. A later edit works, but stays out of flash.
    {
        Edit edit;
        setRevision(202);
        assert(!edit.save());
    }
    assert(copySettings(Copy::Trial) && writes == before);
    // A failed trial goes back to the copy, and everybody who watches the settings sees it.
    {
        Edit edit;
        setRevision(206);
    }
    const uint32_t watched = generation();
    restoreSettings(Copy::Trial);
    assertRevision(config, 202);
    assert(generation() != watched);
    {
        Edit edit;
        setRevision(203);
    }
    // The next copy takes the place of this one.
    assert(copySettings(Copy::Trial));
    restoreSettings(Copy::Trial);
    assertRevision(config, 203);
    {
        Edit edit;
        setRevision(202);
    }
    assert(copySettings(Copy::Trial) && writes == before);
    {
        Edit edit;
        setRevision(204);
        assert(!edit.save());
    }
    readBackend = [](Configuration &) { return false; };
    assert(reload() == ReloadResult::Busy && writes == before);
    setWrite(202, false);
    assert(!saveAndUnlock() && writes == before + 1);
    assert(!save() && writes == before + 1);
    setWrite(202, true);
    assert(savesLocked() && saveAndUnlock() && !savesLocked() && writes == before + 2);
    assertRevision(config, 204);
    assert(!lockIfSaved()); // The edit is only in RAM.
    setRevision(202);
    assert(lockIfSaved() && settingsUntouched());
    setRevision(204);
    assert(!settingsUntouched());
    setRevision(202);
    assert(!saveAndUnlock() && savesLocked()); // Nothing was captured.
    unlockSaves();
    assert(save());

    testCopies();
    // Something is only in RAM, down to the last byte of the settings.
    for (const size_t at : {size_t{0}, sizeof(config) / 2, sizeof(config) - 1})
    {
        uint8_t &byte = reinterpret_cast<uint8_t *>(&config)[at];
        byte ^= 1;
        assert(!lockIfSaved());
        byte ^= 1;
        assert(lockIfSaved());
        unlockSaves();
    }
    // The last save failed, so flash is not certain.
    setWrite(202, false);
    assert(!save() && !lockIfSaved());
    setWrite(202, true);
    assert(save() && lockIfSaved());
    unlockSaves();

    // One is on its way in another task.
    before = writes;
    Producer producer(202);
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    assert(!lockIfSaved() && writes == before);
    service();
    producer.join(true);
    assert(lockIfSaved());
    unlockSaves();
}

// The settings of an older file are converted in RAM, at the start or in a reload.
static void testConverted(bool saved)
{
    setRevision(200);
    const auto expectOneSave = [saved] {
        const unsigned before = writes;
        assert(!lockIfSaved() && !settingsUntouched() && writes == before);
        {
            const Pause pause; // As for sleep or an upload.
            assert(pause);
            service();
            assert(writes == before);
        }
        setWrite(200, saved);
        service();
        service();
        assert(writes == before + 1 && settingsUntouched() == saved && lockIfSaved() == saved);
        unlockSaves();
        setWrite(200, true);
        assert(save() && settingsUntouched());
        service();
        assert(writes == before + 2);
    };
    expectOneSave();

    readBackend = [](Configuration &) { return true; };
    readConverts = true;
    assert(reload() == ReloadResult::Loaded);
    expectOneSave();
    // Somebody else saves first.
    assert(reload() == ReloadResult::Loaded);
    unsigned before = writes;
    assert(save());
    service();
    assert(writes == before + 1 && settingsUntouched());
    // The next file needs nothing.
    assert(reload() == ReloadResult::Loaded);
    readConverts = false;
    assert(reload() == ReloadResult::Loaded);
    before = writes;
    service();
    assert(writes == before && settingsUntouched());
}

// The factory settings of the button are for the RAM: the old file stays and the next start
// converts it again.
static void testFactoryButton()
{
    setRevision(200);
    dropOwedSave();
    setRevision(201);
    writeBackend = [](const Configuration &) -> bool { std::abort(); };
    service();
    service();
    assert(writes == 0 && !settingsUntouched() && !lockIfSaved());
    // Somebody who saves them later wants them in the file.
    setWrite(201, true);
    assert(save() && writes == 1 && settingsUntouched());
}

// The settings file could not be loaded but may be good, so nothing may replace it.
static void testKeptFile()
{
    setRevision(200);
    writeBackend = [](const Configuration &) -> bool { std::abort(); };
    assert(!save() && !lockIfSaved() && !savesLocked() && !settingsUntouched());
    {
        Edit edit;
        assert(edit);
        setRevision(201);
        assert(!edit.save() && !edit);
    }
    Producer producer(202);
    producer.join(false);
    service();
    assertRevision(config, 202); // Changes work until the restart.
    const Pause pause;
    assert(pause);
    // Neither does a file that loads later on.
    readBackend = [](Configuration &) { return true; };
    readConverts = true;
}

// The last test: nothing can be written after it, as before a restart.
static void testStoppedWrites()
{
    unsigned during = 0;
    writeBackend = [&](const Configuration &) { return during += !stopWrites(); };
    unsigned before = writes;
    assert(save() && during == 1 && writes == before + 1);
    assert(stopWrites() && stopWrites());
    assert(!save() && writes == before + 1);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *mode = argv[1];
    loopTask = std::this_thread::get_id();

    {
        Edit uninitialized;
        assert(!uninitialized);
        assert(!uninitialized.save());
        assert(!save());
        service();
    }
    {
        const Read read;
        assert(!read);
    }
    failPsram = strcmp(mode, "fallback") == 0 || strcmp(mode, "no_slot") == 0;
    failInternal = strcmp(mode, "no_slot") == 0;
    mock::failMutex = strcmp(mode, "no_mutex") == 0;
    mock::failCompletion = strcmp(mode, "no_completion") == 0;

    if (strncmp(mode, "converted", 9) == 0)
    {
        assert(initialize(Start::Converted));
        testConverted(strcmp(mode, "converted") == 0);
        printf("Save after a conversion passed, %s\n", mode);
        return 0;
    }
    if (strcmp(mode, "factory_button") == 0)
    {
        assert(initialize(Start::Converted));
        testFactoryButton();
        puts("The factory button changes no file");
        return 0;
    }
    if (strcmp(mode, "kept_file") == 0)
    {
        assert(initialize(Start::KeepFile));
        testKeptFile();
        assert(reload() == ReloadResult::Loaded);
        service();
        assert(!save() && !lockIfSaved() && writes == 0);
        puts("A settings file that may be good is kept");
        return 0;
    }
    const bool unavailable = failInternal || mock::failMutex || mock::failCompletion;
    assert(initialize() == !unavailable);
    assert(editsAvailable() == !mock::failMutex);
    config.pwr_stanby_delay = 60;
    publishStandbyDelay(config.pwr_stanby_delay); // Boot publication after factory-reset check.
    assert(standbyDelayMs() == 60000);
    constexpr size_t slotAlignment = alignof(SaveSlot<Configuration>);
    if (psramAllocations)
        assert(psramAlignment == slotAlignment);
    if (internalAllocations)
        assert(internalAlignment == slotAlignment);

    if (unavailable)
    {
        {
            const Read read;
            assert(static_cast<bool>(read) == !mock::failMutex);
        }
        {
            Edit edit;
            assert(static_cast<bool>(edit) == !mock::failMutex);
            if (edit)
            {
                setRevision(1);
                config.pwr_stanby_delay = 0;
            }
            assert(!edit.save());
            assert(standbyDelayMs() == (mock::failMutex ? 60000UL : 0UL));
        }
        assert(!save());
        assert(!lockIfSaved());
        service();
        assert(writes == 0);
        assert(pauseIfIdle());
        assert(resume());
        invokeRestart();
    }
    else
    {
        const unsigned allocations = psramAllocations + internalAllocations;
#ifdef BOARD_HAS_PSRAM
        assert(psramAllocations == 1);
        assert(internalAllocations == static_cast<unsigned>(failPsram));
#else
        assert(psramAllocations == 0 && internalAllocations == 1);
#endif
        testLoopSavesDirectly();
        testIdleContention();
        testPendingContention();
        testWorkerSaveFunction();
        testSnapshotAndSecondProducer();
        testTimeoutBeforeClaim();
        testTimeoutWhileWriting(true);
        testTimeoutWhileWriting(false);
        testTimeoutRacesWithCompletion(true);
        testTimeoutRacesWithCompletion(false);
        testPauseAndResume();
        testPauseGuard();
        testRestartWhilePending(true);
        testRestartWhilePending(false);
        testRestartWhilePaused();
        assert(psramAllocations + internalAllocations == allocations);
        testLockedSaves();
        testPublishedStandby();
        testReadGeneration();
        // Only the initial slot and the two stored copies allocate, including
        // a failed PSRAM attempt for each when falling back to internal RAM.
        assert(psramAllocations + internalAllocations == 3 * allocations);
        testStoppedWrites();
    }

    printf("Configuration persistence adapter tests passed, SOC_UART_NUM=%d, %s, config=%zu bytes\n",
           SOC_UART_NUM, mode, sizeof(Configuration));
}
