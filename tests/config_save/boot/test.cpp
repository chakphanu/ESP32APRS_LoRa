// What a start does with each result of the settings file: when it writes the factory
// settings, removes the key and lets later saves through.
#include "main.h"
#include "LITTLEFS.h"
#include "esp_partition.h"
#include "config_persistence.h"
#include "messaging/signed_at.h"
#include "settings/pins.h"
#include <cassert>
#include <string>

fs::LITTLEFSFS LITTLEFS;
Configuration config;

// The chip of the test: which pins its startup has reserved, and whether it has found a PSRAM.
static uint64_t reserved;
static bool psram;
extern "C" bool esp_gpio_is_reserved(uint64_t mask) { return reserved & mask; }
bool esp_psram_is_initialized() { return psram; }

static LoadResult result;
static std::string calls;
static uint64_t pinsAtLoad;

LoadResult loadConfiguration(const char *filename, Configuration &)
{
    assert(std::string(filename) == "/default.cfg");
    calls += "load ";
    pinsAtLoad = fw::settings::foundMemoryPins;
    return result;
}
bool saveConfiguration(const char *filename, const Configuration &saved)
{
    assert(std::string(filename) == "/default.cfg" && &saved == &config);
    calls += "save ";
    return true;
}
void defaultConfig(Configuration &target)
{
    assert(&target == &config);
    calls += "factory ";
}
bool fw::signed_at::forgetKey()
{
    calls += "forget ";
    return true;
}
bool fw::settings::initialize(Start start)
{
    calls += start == Start::Saved ? "saved" : start == Start::Converted ? "converted" : "keep";
    return true;
}

static void expectPins(uint64_t wanted)
{
    fw::settings::foundMemoryPins = 0;
    loadBootConfiguration();
    assert(pinsAtLoad == wanted);
}

static void expect(LoadResult loaded, const char *wanted)
{
    result = loaded;
    calls.clear();
    loadBootConfiguration();
    if (calls != wanted)
        printf("got \"%s\", not \"%s\"\n", calls.c_str(), wanted);
    assert(calls == wanted);
}

int main()
{
    expect({true, false, false}, "load saved");
    expect({true, true, false}, "load converted");
    // No file, or only damaged ones.
    expect({false, false, false}, "load factory forget save saved");
    // The file may be good: nothing is written and the key stays.
    expect({false, false, true}, "load factory keep");
    // An unreadable primary with a usable backup. Even a converted backup
    // must stay in RAM without a scheduled save.
    expect({true, false, true}, "load keep");
    expect({true, true, true}, "load keep");
    // A failed mount must not look like a successful empty filesystem.
    assert(flashReads == 0 && !LITTLEFS.formatAttempts);
    LITTLEFS.mounted = false;
    found = false;
    expect({}, "factory keep");
    found = true;
    expect({}, "factory keep"); // Even the very last byte has to be erased.
    erased = true;
    readFailure = true;
    expect({}, "factory keep");
    assert(!LITTLEFS.formatAttempts);
    readFailure = false;
    LITTLEFS.formatWorks = false;
    expect({}, "factory keep");
    assert(LITTLEFS.formatAttempts == 1);
    LITTLEFS.formatWorks = true;
    expect({}, "load factory forget save saved");
    assert(LITTLEFS.formatAttempts == 2);
    expect({true, false, false}, "load saved");
    assert(LITTLEFS.formatAttempts == 2);
    puts("What a start writes passed");

    using fw::settings::pinRange;
#ifdef CONFIG_IDF_TARGET_ESP32S3
    reserved = ~uint64_t{0}; // Tells nothing here: the pins of the PSRAM are not in it.
    expectPins(0);
    psram = true;
    expectPins(pinRange(33, 37));
#else
    psram = true;
    reserved = pinRange(6, 11);
    expectPins(0);
    reserved |= pinRange(16, 17) | pinRange(1, 3); // The flash inside a PICO-D4, and a UART.
    expectPins(pinRange(16, 17));
#endif
    puts("Pins that only some chips need passed");
}
