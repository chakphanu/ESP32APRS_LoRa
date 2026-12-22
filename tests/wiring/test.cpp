#include "commands/at_parser.h"
#include "commands/setting_commands.h"
#include "config.h"
#include "config/groups.h"
#include "config/wiring.h"
#include "json_fields.h"
#include "LITTLEFS.h"
#include "settings/groups.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>

fs::LITTLEFSFS LITTLEFS;
Configuration config;
time_t systemUptime = 0;
#ifdef BUOY
unsigned long timeLEDoff = 0, timeLEDon = 0;
#endif

using namespace fw::settings;

static int8_t &pinAt(Configuration &settings, const WiredPin &pin) { return reinterpret_cast<int8_t *>(&settings)[pin.offset]; }

// A restart, with a change of the file.
template <typename Change> static bool customAfter(const Configuration &before, Change change)
{
    JsonDocument doc;
    toJson(before, doc);
    change(doc);
    const auto after = std::make_unique<Configuration>();
    std::memset(static_cast<void *>(after.get()), 0, sizeof(Configuration));
    fromJson(doc, *after);
    for (const WiredPin &pin : wiredPins)
        assert(storedPin(*after, pin) == storedPin(before, pin));
    return after->custom_wiring;
}
static const auto asItIs = [](JsonDocument &) {};
static const auto older = [](JsonDocument &doc) { doc.remove("customWiring"); };
static const auto off = [](JsonDocument &doc) { doc["customWiring"] = false; };

static void set(bool custom)
{
    for (const LiveGroup &in : liveGroups())
        if (&in.group == &wiringGroup)
        {
            alignas(8) uint8_t draft[maxDraft] = {};
            readLive(in.group, &config, draft);
            assert(assign(in.group.fields[0], draft, {Value::Type::Flag, custom ? 1.0 : 0.0}) == Issue::None);
            writeLive(in.group, &config, draft);
            return;
        }
    assert(false);
}

static String at(const char *name, fw::at::Form form, const char *value = "")
{
    fw::at::Request request{};
    request.name = name;
    request.form = form;
    request.value = value;
    return *fw::at::settingCommand(request, config, AtSource::Serial);
}

int main()
{
    assert(wiredPins.count == WIRED);
    std::memset(static_cast<void *>(&config), 0, sizeof(config));
    restoreWiring(config);
    config.uart2_rx_gpio = 7;
    assert(!wiredOtherwise(config));
    assert(!customAfter(config, asItIs) && !customAfter(config, older));
    config.custom_wiring = true;
    assert(customAfter(config, asItIs) && !customAfter(config, older) && !customAfter(config, off));
    config.custom_wiring = false;

    for (const WiredPin &pin : wiredPins)
    {
        int8_t &stored = pinAt(config, pin);
        stored = pin.offset == offsetof(Configuration, pwr_active) ? !pin.value : -1;
        assert(wiredOtherwise(config));
        // Whatever the file says, or if it is from a version without the setting.
        assert(customAfter(config, asItIs) && customAfter(config, older) && customAfter(config, off));

        config.custom_wiring = true;
        set(true);
        assert(config.custom_wiring && stored != pin.value);
        set(false);
        assert(!config.custom_wiring && !wiredOtherwise(config));

        stored = pin.offset == offsetof(Configuration, pwr_active) ? !pin.value : -1;
        config.custom_wiring = true;
        assert(at("CUSTOM_WIRING", fw::at::Form::Query) == "1");
        assert(at("CUSTOM_WIRING", fw::at::Form::Set, "2") == "ERR" && stored != pin.value);
        assert(at("CUSTOM_WIRING", fw::at::Form::Set, "0") == "OK");
        assert(!config.custom_wiring && !wiredOtherwise(config));
    }
    assert(config.uart2_rx_gpio == 7);
    std::printf("%u pins of %s passed\n", wiredPins.count, fw::board::profile.name);
}
