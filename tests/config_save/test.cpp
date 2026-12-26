#include "config.h"
#include "LITTLEFS.h"
#include "save_slot.h"
#include <ArduinoJson.h>
#include <array>
#include <condition_variable>
#include <mutex>
#include <thread>

fs::LITTLEFSFS LITTLEFS;

using Slot = fw::settings::SaveSlot<Configuration>;
using Ticket = Slot::Ticket;

static constexpr const char *primary = "/default.cfg";
static constexpr const char *backup = "/last.cfg";
static constexpr const char *stage = "/last.tmp";

static Configuration makeRevision(unsigned number)
{
    Configuration revision{};
    revision.tx_timeslot = 2000 + number;
    revision.wifi_sta[2].enable = number % 2 == 0;
    snprintf(revision.ntp_host, sizeof(revision.ntp_host),
             number % 2 == 0 ? "time-%u.example" : "t%u", number);
    strcpy(revision.wifi_sta[2].wifi_ssid, number % 2 == 0 ? "Long-Network-Name" : "B");
    strcpy(revision.trk_comment, number % 2 == 0 ? "Long tracker comment" : "B");
    return revision;
}

static void assertRevision(const Configuration &actual, const Configuration &expected)
{
    assert(actual.tx_timeslot == expected.tx_timeslot);
    assert(actual.wifi_sta[2].enable == expected.wifi_sta[2].enable);
    assert(strcmp(actual.ntp_host, expected.ntp_host) == 0);
    assert(strcmp(actual.wifi_sta[2].wifi_ssid, expected.wifi_sta[2].wifi_ssid) == 0);
    assert(strcmp(actual.trk_comment, expected.trk_comment) == 0);
}

static void assertPublished(const Configuration &expected)
{
    assert(LITTLEFS.files.at(primary) == LITTLEFS.files.at(backup));
    assert(!LITTLEFS.exists(stage));
    JsonDocument doc;
    assert(!deserializeJson(doc, LITTLEFS.files.at(primary)));
    assert(doc["txTimeSlot"].as<unsigned>() == expected.tx_timeslot);
    assert(doc["ntpHost"] == expected.ntp_host);
    assert(doc["WiFiSTA"][7] == expected.wifi_sta[2].wifi_ssid);
    assert(doc["trkComment"] == expected.trk_comment);
    Configuration loaded{};
    assert(loadConfiguration(primary, loaded));
    assertRevision(loaded, expected);
    assert(loadConfiguration(backup, loaded));
    assertRevision(loaded, expected);
}

static void testSuccessfulSave()
{
    LITTLEFS = {};
    Slot slot;
    const auto revision = makeRevision(0);
    const Ticket requested = slot.submit(revision);
    assert(requested != 0);

    Ticket claimed = 0;
    const Configuration *snapshot = slot.claim(claimed);
    assert(snapshot && claimed == requested);
    assertRevision(*snapshot, revision);

    const bool result = saveConfiguration(primary, *snapshot);
    assert(result);
    assert(slot.complete(claimed, result));

    bool saved = false;
    assert(slot.collect(requested, saved) && saved);
    assertPublished(revision);
}

static void testTimeoutBeforeClaim()
{
    LITTLEFS = {};
    Slot slot;
    const auto first = makeRevision(0);
    const auto second = makeRevision(1);
    assert(saveConfiguration(primary, first));
    const auto previous = LITTLEFS.files;

    const Ticket requested = slot.submit(second);
    assert(requested != 0);
    bool saved = true;
    assert(!slot.collect(requested, saved));
    assert(slot.cancel(requested));
    assert(!slot.cancel(requested));

    Ticket claimed = requested;
    assert(!slot.claim(claimed) && claimed == 0);
    assert(!slot.collect(requested, saved) && saved);
    assert(LITTLEFS.files == previous);

    const Ticket retry = slot.submit(second);
    assert(retry != 0 && retry != requested);
    assert(!slot.cancel(requested));
    const Configuration *snapshot = slot.claim(claimed);
    assert(snapshot && claimed == retry);
    assert(slot.complete(claimed, saveConfiguration(primary, *snapshot)));
    assert(slot.collect(retry, saved) && saved);
    assertPublished(second);
}

static void testTimeoutAfterClaim()
{
    LITTLEFS = {};
    Slot slot;
    const auto revision = makeRevision(0);
    const Ticket requested = slot.submit(revision);
    Ticket claimed = 0;
    const Configuration *snapshot = slot.claim(claimed);
    assert(snapshot && claimed == requested);

    bool saved = true;
    assert(!slot.cancel(requested));
    assert(!slot.collect(requested, saved) && saved);
    assert(LITTLEFS.files.empty());

    assert(slot.complete(claimed, saveConfiguration(primary, *snapshot)));
    assert(!slot.cancel(requested));
    saved = false;
    assert(slot.collect(requested, saved) && saved);
    assert(!slot.collect(requested, saved));
    assertPublished(revision);
}

static void testReloadOwnsSnapshot()
{
    Slot slot;
    const auto first = makeRevision(0);
    const auto second = makeRevision(1);
    assert(!slot.endReload());
    assert(slot.pauseIfIdle() && !slot.beginReload(first) && !slot.endReload() && slot.resume());
    const Ticket submitted = slot.submit(first);
    assert(submitted && !slot.beginReload(second));
    Ticket ticket = 0;
    const Configuration *snapshot = slot.claim(ticket);
    assert(snapshot && ticket == submitted && !slot.beginReload(second));
    assertRevision(*snapshot, first);
    assert(slot.complete(ticket, true) && !slot.beginReload(second));
    bool saved = false;
    assert(slot.collect(ticket, saved) && saved);

    Configuration *candidate = slot.beginReload(second);
    assert(candidate && candidate == snapshot);
    assertRevision(*candidate, second);
    candidate->tx_timeslot = 123;
    assert(!slot.pauseIfIdle() && !slot.resume() && !slot.beginReload(first));
    assert(!slot.submit(first) && !slot.claim(ticket) && !slot.cancel(submitted));
    assert(!slot.complete(submitted, false) && !slot.collect(submitted, saved));
    assert(candidate->tx_timeslot == 123);
    assert(slot.endReload() && !slot.endReload());

    // A discarded reload must not leak into a later save.
    const Ticket next = slot.submit(first);
    assert(next && next != submitted && slot.claim(ticket) == snapshot && ticket == next);
    assertRevision(*snapshot, first);
    assert(slot.complete(ticket, false) && slot.collect(next, saved) && !saved);
}

static void testSleepAndRestart()
{
    LITTLEFS = {};
    Slot slot;
    const auto first = makeRevision(0);
    const auto second = makeRevision(1);
    assert(!slot.resume());

    const Ticket requested = slot.submit(first);
    assert(requested != 0 && !slot.pauseIfIdle());
    Ticket claimed = 0;
    const Configuration *snapshot = slot.claim(claimed);
    assert(snapshot && claimed == requested && !slot.pauseIfIdle());
    assert(slot.complete(claimed, saveConfiguration(primary, *snapshot)));
    assert(!slot.pauseIfIdle());

    bool saved = false;
    assert(slot.collect(requested, saved) && saved);
    assert(slot.pauseIfIdle());
    assert(!slot.pauseIfIdle());
    const auto persisted = LITTLEFS.files;
    assert(slot.submit(second) == 0);
    assert(!slot.claim(claimed) && claimed == 0);
    assert(LITTLEFS.files == persisted);

    assert(slot.resume());
    assert(!slot.resume());
    const Ticket next = slot.submit(second);
    assert(next != 0 && next != requested);
    snapshot = slot.claim(claimed);
    assert(snapshot && claimed == next);
    assert(slot.complete(claimed, saveConfiguration(primary, *snapshot)));
    assert(slot.collect(next, saved) && saved);
    assert(slot.pauseIfIdle());

    // Model reboot with the persisted files and no transient slot or FS state.
    const auto rebootFiles = LITTLEFS.files;
    LITTLEFS = {};
    LITTLEFS.files = rebootFiles;
    assertPublished(second);

    Slot rebooted;
    const Ticket afterReboot = rebooted.submit(first);
    assert(afterReboot != 0 && rebooted.cancel(afterReboot));
}

static void testFullAndStaleTickets()
{
    LITTLEFS = {};
    Slot slot;
    Configuration live = makeRevision(0);
    const auto first = live;
    const auto second = makeRevision(1);
    const Ticket firstTicket = slot.submit(live);
    assert(firstTicket != 0);

    live = second;
    assert(slot.submit(live) == 0);
    assert(!slot.complete(firstTicket, true));
    assert(!slot.cancel(0));
    Ticket claimed = 0;
    const Configuration *snapshot = slot.claim(claimed);
    assert(snapshot && claimed == firstTicket);
    assertRevision(*snapshot, first);

    Ticket duplicate = claimed;
    assert(!slot.claim(duplicate) && duplicate == 0);
    assert(slot.submit(live) == 0);
    live = makeRevision(2);
    assertRevision(*snapshot, first);

    assert(slot.complete(claimed, saveConfiguration(primary, *snapshot)));
    assert(!slot.complete(claimed, false));
    assert(slot.submit(live) == 0);
    bool saved = false;
    assert(!slot.collect(0, saved) && !saved);
    assert(slot.collect(firstTicket, saved) && saved);
    assert(!slot.collect(firstTicket, saved));
    assertPublished(first);
    const auto firstBytes = LITTLEFS.files.at(primary);

    live = second;
    const Ticket secondTicket = slot.submit(live);
    assert(secondTicket != 0 && secondTicket != firstTicket);
    assert(!slot.cancel(firstTicket));
    assert(!slot.collect(firstTicket, saved));
    snapshot = slot.claim(claimed);
    assert(snapshot && claimed == secondTicket);
    assert(!slot.complete(firstTicket, false));
    assert(!slot.complete(duplicate, true));
    assertRevision(*snapshot, second);
    assert(slot.complete(claimed, saveConfiguration(primary, *snapshot)));
    saved = false;
    assert(!slot.collect(firstTicket, saved) && !saved);
    assert(slot.submit(first) == 0);
    assert(slot.collect(secondTicket, saved) && saved);
    assertPublished(second);
    assert(LITTLEFS.files.at(primary) != firstBytes);
}

static void testFailedSaveAfterClaim()
{
    const auto first = makeRevision(0);
    const auto second = makeRevision(1);
    for (bool primaryFails : {false, true})
    {
        LITTLEFS = {};
        Slot slot;
        assert(saveConfiguration(primary, first));
        const auto previous = LITTLEFS.files;
        const Ticket requested = slot.submit(second);
        assert(requested != 0);
        Ticket claimed = 0;
        const Configuration *snapshot = slot.claim(claimed);
        assert(snapshot && claimed == requested);

        // The requester reaches its timeout before the write finishes.
        assert(!slot.cancel(requested));
        bool saved = true;
        assert(!slot.collect(requested, saved) && saved);
        LITTLEFS.limitedPath = primaryFails ? primary : stage;
        LITTLEFS.limit = 32;
        const bool result = saveConfiguration(primary, *snapshot);
        // Without the primary the next start uses the new copy, so that one is a success.
        assert(result == primaryFails && slot.complete(claimed, result));
        assert(slot.submit(first) == 0);
        assert(!slot.collect(0, saved) && saved);
        assert(slot.collect(requested, saved) && saved == primaryFails);
        assert(!slot.collect(requested, saved));

        if (!primaryFails)
            assert(LITTLEFS.files == previous);
        else
            assert(!LITTLEFS.exists(primary));
        assert(!LITTLEFS.exists(stage));
        const auto persisted = LITTLEFS.files;
        LITTLEFS = {};
        LITTLEFS.files = persisted;
        Configuration loaded{};
        assert(loadConfiguration(primary, loaded));
        assertRevision(loaded, primaryFails ? second : first);
        assertPublished(primaryFails ? second : first);

        const Ticket retry = slot.submit(second);
        assert(retry != 0 && retry != requested);
        snapshot = slot.claim(claimed);
        assert(snapshot && claimed == retry);
        assert(slot.complete(claimed, saveConfiguration(primary, *snapshot)));
        assert(slot.collect(retry, saved) && saved);
        assertPublished(second);
    }
}

static void testConcurrentProducers()
{
    constexpr unsigned count = 8;
    LITTLEFS = {};
    Slot slot;
    std::mutex mutex;
    std::condition_variable changed;
    unsigned submitted = 0;
    bool finished = false;
    std::array<std::thread, count> producers;
    std::array<Ticket, count> tickets{};

    for (unsigned i = 0; i < count; ++i)
    {
        producers[i] = std::thread([&, i] {
            std::unique_lock<std::mutex> lock(mutex);
            tickets[i] = slot.submit(makeRevision(i));
            ++submitted;
            changed.notify_all();
            changed.wait(lock, [&] { return finished; });

            bool saved = false;
            const bool collected = slot.collect(tickets[i], saved);
            assert(collected == (tickets[i] != 0));
            assert(saved == collected);
            assert(!slot.collect(tickets[i], saved));
        });
    }

    Ticket claimed = 0;
    const Configuration *snapshot = nullptr;
    unsigned winner = count;
    {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [&] { return submitted == count; });
        for (unsigned i = 0; i < count; ++i)
        {
            if (tickets[i] != 0)
            {
                assert(winner == count);
                winner = i;
            }
        }
        assert(winner < count);
        snapshot = slot.claim(claimed);
        assert(snapshot && claimed == tickets[winner]);
    }

    const auto expected = makeRevision(winner);
    assertRevision(*snapshot, expected);
    const bool result = saveConfiguration(primary, *snapshot);
    assert(result);
    {
        std::lock_guard<std::mutex> lock(mutex);
        assert(slot.complete(claimed, result));
        finished = true;
    }
    changed.notify_all();
    for (auto &producer : producers)
        producer.join();

    assertPublished(expected);
    assert(slot.pauseIfIdle());
}

int main()
{
    testSuccessfulSave();
    testTimeoutBeforeClaim();
    testTimeoutAfterClaim();
    testReloadOwnsSnapshot();
    testSleepAndRestart();
    testFullAndStaleTickets();
    testFailedSaveAfterClaim();
    testConcurrentProducers();
    printf("Configuration save slot tests passed, SOC_UART_NUM=%d\n", SOC_UART_NUM);
}
