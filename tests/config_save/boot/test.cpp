// What a start does with each result of the settings file: when it writes the factory
// settings, removes the key and lets later saves through.
#include "main.h"
#include "LITTLEFS.h"
#include "config_persistence.h"
#include "messaging/signed_at.h"
#include <cassert>
#include <string>

fs::LITTLEFSFS LITTLEFS;
Configuration config;

static LoadResult result;
static std::string calls;

LoadResult loadConfiguration(const char *filename, Configuration &)
{
    assert(std::string(filename) == "/default.cfg");
    calls += "load ";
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
    puts("What a start writes passed");
}
