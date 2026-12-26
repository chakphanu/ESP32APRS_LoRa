// Reads one command per line and prints the settings after it, see golden.py:
//   {...}    load this file as a device does after a start
//   +{...}   load it over the settings of the command before
//   factory  set the factory settings, also over the settings of the command before
//   fresh    the settings before any file is loaded
#include "config.h"
#include "LITTLEFS.h"
#include "json_fields.h"
#include <ctime>
#include <iostream>
#include <new>
#include <string>

fs::LITTLEFSFS LITTLEFS;
Configuration config;

namespace {

constexpr const char *primary = "/default.cfg";

void restart()
{
    // The padding too, so that the hash below is always the same.
    memset(static_cast<void *>(&config), 0, sizeof(config));
    new (&config) Configuration;
}

bool load(const std::string &file, bool &converted)
{
    LITTLEFS = {};
    LITTLEFS.files[primary] = file;
    JsonDocument doc;
    if (deserializeJson(doc, file))
        return false;
    const bool complete = fw::settings::isSettingsFile(doc);
    const LoadResult result = loadConfiguration(primary, config);
    if (result.loaded != complete)
        return false;
    converted = result.converted;
    // Without one of the keys that tell a settings file, only the values are of interest.
    if (!complete)
        converted = fw::settings::fromJson(doc, config);
    return true;
}

// Changes when a value lands in another member, also if save and load agree about it.
unsigned long long hashOfMembers()
{
    unsigned long long hash = 14695981039346656037ULL;
    const auto *bytes = reinterpret_cast<const unsigned char *>(&config);
    for (size_t i = 0; i < sizeof(config); ++i)
        hash = (hash ^ bytes[i]) * 1099511628211ULL;
    return hash;
}

} // namespace

int main()
{
    std::string line;
    while (std::getline(std::cin, line))
    {
        bool loaded = true, converted = false;
        if (line == "factory")
            defaultConfig(config);
        else if (line[0] == '+')
            loaded = load(line.substr(1), converted);
        else
        {
            restart();
            if (line != "fresh")
                loaded = load(line, converted);
        }
        LITTLEFS = {};
        // Compare only this product's fields, without carrying over keys from another file.
        Configuration output = config;
        output.keep_absent_keys = false;
        if (!loaded || !saveConfiguration(primary, output))
            return 1;
        std::cout << LITTLEFS.files.at(primary) << '\t' << converted << '\t' << hashOfMembers() << '\n';
    }
}
