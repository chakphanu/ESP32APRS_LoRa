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
#ifdef BUOY
unsigned long timeLEDoff = 0, timeLEDon = 0;
#endif

using namespace fw::settings;

static int8_t &pinAt(Configuration &settings, const WiredPin &pin) { return reinterpret_cast<int8_t *>(&settings)[pin.offset]; }

// What the board does not have there. Also pins that it leaves open are fixed in the radio.
static int8_t otherThan(const WiredPin &pin)
{
    if (pin.offset == offsetof(Configuration, pwr_active))
        return !pin.value;
    return pin.value == -1 ? 21 : -1;
}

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

static String at(const char *name, fw::at::Form form, const char *value = "", AtSource source = AtSource::Serial)
{
    fw::at::Request request{};
    request.name = name;
    request.form = form;
    request.value = value;
    return *fw::at::settingCommand(request, config, source);
}

// Each wired pin has one field on the pages, and one command, that is fixed with it.
static unsigned fieldsWired()
{
    unsigned count = 0;
    for (const LiveGroup &in : liveGroups())
        for (unsigned row = 0; row < (in.rows ? in.rows : 1); ++row)
            for (unsigned i = 0; i < in.group.count; ++i)
                count += isWired(in, i, row);
    return count;
}

static void testCommands()
{
    using fw::at::Form;
    constexpr const char *names[] = {
        "RF_NSS_GPIO", "RF_SCLK_GPIO", "RF_MISO_GPIO", "RF_MOSI_GPIO", "RF_RESET_GPIO", "RF_DIO0_GPIO", "RF_DIO1_GPIO", "RF_DIO2_GPIO",
        "RF_RX_GPIO", "RF_TX_GPIO", "UART0_RX_GPIO", "UART0_TX_GPIO", "UART1_RX_GPIO", "UART1_TX_GPIO", "I2C_SDA_PIN", "I2C_SCK_PIN",
        "I2C1_SDA_PIN", "I2C1_SCK_PIN", "PWR_GPIO", "PWR_ACTIVE"};
    unsigned refused = 0;
    for (const char *name : names)
    {
        const String present = at(name, Form::Query);
        assert(present != "ERR");
        assert(at(name, Form::Set, present.c_str()) == "OK"); // What it has already.
        const char *const other = !std::strcmp(name, "PWR_ACTIVE") ? (present == "1" ? "0" : "1") : present == "-1" ? "21" : "-1";
        const auto before = std::make_unique<Configuration>(config);
        const bool fixed = at(name, Form::Set, other) == "ERR";
        // In a message as well, unless the switch comes before.
        assert((at(name, Form::Set, other, AtSource::Message) == "ERR") == fixed);
        if (fixed)
        {
            ++refused;
            assert(at(name, Form::Query) == present);
            assert(at("CUSTOM_WIRING", Form::Set, "1", AtSource::Message) == "OK");
            assert(at(name, Form::Set, other, AtSource::Message) == "OK" && at(name, Form::Query) == other);
        }
        config = *before;
    }
    assert(refused == wiredPins.count);
}

// The pins of the LNA and of the radio supply must not switch with TX.
static void testTransmitPin()
{
#ifdef T_BEAM_S3_1W
    for (const AtSource source : {AtSource::Serial, AtSource::Message})
        for (const char *pin : {"21", "40"})
            assert(at("RF_TX_GPIO", fw::at::Form::Set, pin, source) == "ERR" && config.rf.tx_gpio == -1);
    // Older firmware could store it. The device goes on with it, and the page tells.
    config.rf.tx_gpio = config.rf.rx_gpio;
    assert(customAfter(config, older));
    config.rf.tx_gpio = -1;
#endif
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
    testCommands();
    testTransmitPin();
    // No page shows DIO2 of the radio.
    unsigned shown = 0;
    for (const WiredPin &pin : wiredPins)
        shown += pin.offset != offsetof(Configuration, rf) + offsetof(RadioConfig, dio2_gpio);
    assert(fieldsWired() == shown);

    for (const WiredPin &pin : wiredPins)
    {
        int8_t &stored = pinAt(config, pin);
        stored = otherThan(pin);
        assert(wiredOtherwise(config));
        // Whatever the file says, or if it is from a version without the setting.
        assert(customAfter(config, asItIs) && customAfter(config, older) && customAfter(config, off));

        config.custom_wiring = true;
        set(true);
        assert(config.custom_wiring && stored != pin.value);
        set(false);
        assert(!config.custom_wiring && !wiredOtherwise(config));

        stored = otherThan(pin);
        config.custom_wiring = true;
        assert(at("CUSTOM_WIRING", fw::at::Form::Query) == "1");
        assert(at("CUSTOM_WIRING", fw::at::Form::Set, "2") == "ERR" && stored != pin.value);
        assert(at("CUSTOM_WIRING", fw::at::Form::Set, "0") == "OK");
        assert(!config.custom_wiring && !wiredOtherwise(config));
    }
    assert(config.uart2_rx_gpio == 7);
    std::printf("%u pins of %s passed\n", wiredPins.count, fw::board::profile.name);
}
