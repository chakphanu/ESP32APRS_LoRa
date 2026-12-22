// A save that fails at any step, or loses the power there. The next start must load what
// the answer said: the new settings after true, the ones before after false.
#include "config.h"
#include "config_paths.h"
#include "LITTLEFS.h"
#include <cassert>
#include <cstdio>
#include <utility>

fs::LITTLEFSFS LITTLEFS;
using namespace fw::config_paths;

static const char *what = "";
static unsigned runs = 0, wrong = 0;

static Configuration revision(unsigned slot)
{
    static Configuration settings;
    settings.tx_timeslot = slot; // Files of the same size.
    return settings;
}

// 0 without usable settings.
static unsigned afterRestart(Files files)
{
    disk = {};
    disk.files = std::move(files);
    static Configuration loaded;
    loaded.tx_timeslot = 0;
    return loadConfiguration(primaryFile, loaded) ? loaded.tx_timeslot : 0;
}

static void expect(bool good, unsigned loaded)
{
    ++runs;
    if (good)
        return;
    printf("%s: step %u, %u failures, part %d: the next start has %u\n", what, disk.failAt + disk.cutAt, disk.failures,
           disk.keepsPart, loaded);
    ++wrong;
}

static void testFrom(const char *name, const Files &before, unsigned size)
{
    what = name;
    const Configuration next = revision(size);
    disk = {};
    disk.files = before;
    assert(saveConfiguration(primaryFile, next));
    const unsigned steps = disk.step;
    assert(steps > 10 && afterRestart(disk.files) == size);

    for (unsigned at = 1; at <= steps + 2; ++at)
    {
        Disk start;
        start.files = before;
        start.cutAt = at;
        disk = start;
        saveConfiguration(primaryFile, next);
        if (disk.step >= at)
        {
            const Files left = disk.atCut;
            const unsigned loaded = afterRestart(left);
            disk = start;
            expect(loaded == 2000 || loaded == size, loaded);
            // And the save works again.
            disk = {};
            disk.files = left;
            assert(saveConfiguration(primaryFile, next) && afterRestart(disk.files) == size);
        }
        start.cutAt = 0;
        start.failAt = at;
        for (const unsigned failures : {1u, 2u, 3u, 4u, 1000u})
            for (const bool part : {false, true})
            {
                start.failures = failures;
                start.keepsPart = part;
                disk = start;
                const bool saved = saveConfiguration(primaryFile, next);
                const unsigned loaded = afterRestart(disk.files);
                disk = start;
                expect(loaded == (saved ? size : 2000), loaded);
            }
    }
}

int main()
{
    disk = {};
    assert(saveConfiguration(primaryFile, revision(2000)));
    const Files both = disk.files;
    assert(both.size() == 2 && both.at(primaryFile) == both.at(backupFile));
    for (const unsigned size : {3000u, 10000u}) // Of the same length, and longer.
    {
        testFrom("both files", both, size);
        testFrom("only default.cfg", {{primaryFile, both.at(primaryFile)}}, size);
        testFrom("only last.cfg", {{backupFile, both.at(backupFile)}}, size);
        Files damaged = both;
        damaged[primaryFile].resize(100);
        testFrom("damaged default.cfg", damaged, size);
        damaged = both;
        damaged[backupFile].resize(100);
        testFrom("damaged last.cfg", damaged, size);
        // Left by a power cut in an earlier save, of settings that were never in use.
        Files stale = both;
        disk = {};
        saveConfiguration(primaryFile, revision(4000));
        stale[saveStageFile] = disk.files.at(primaryFile);
        testFrom("old last.tmp", stale, size);
    }
    printf("The next start agrees with the answer in %u of %u failed saves\n", runs - wrong, runs);
    return wrong != 0;
}
