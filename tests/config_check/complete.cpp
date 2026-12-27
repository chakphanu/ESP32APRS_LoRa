// Every setting must be in the settings file, or it is lost at the next restart.
#include "config.h"
#include "LITTLEFS.h"
#include "config/groups.h"
#include "core/chip.h"
#include "core/features.h"
#include "json_fields.h"
#include "normalize.h"
#include <cassert>
#include <cstdio>
#include <ctime>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

fs::LITTLEFSFS LITTLEFS;
Configuration config;

using namespace fw::settings;
#include "members.inc" // members(struct, visit), from members.py

static unsigned lost = 0, leaves = 0;

static std::string fileOf(const Configuration &settings)
{
    JsonDocument doc;
    toJson(settings, doc);
    std::string file;
    serializeJson(doc, file);
    return file;
}

// Members that this chip or this firmware does not use, so that they have no key.
static bool unused(const std::string &name)
{
    const auto starts = [&name](const char *prefix) { return name.rfind(prefix, 0) == 0; };
    // keep_absent_keys says where the settings came from, not what they are.
    return name == "i2c_rst_pin" || name == "keep_absent_keys" || (SOC_I2C_NUM < 2 && starts("i2c1_")) || (SOC_UART_NUM < 3 && starts("uart2_")) ||
           (!fw::feature::rf2 && (starts("rf1.") || name.find("2rf2") != std::string::npos || name == "msg_rf2")) ||
           (!fw::feature::pppos && starts("ppp_")) || (!fw::feature::mqtt && (starts("mqtt_") || name == "en_mqtt")) ||
           (!fw::feature::syslog && (starts("syslog_") || name == "en_syslog")) ||
           (!fw::feature::bluetooth && starts("bt_")) || (fw::chip::esp32 && starts("bt_uuid"));
}

// Changes one value after the other in config and looks whether the file changes too.
struct Visitor
{
    std::string path;

    void compare(const std::string &name, const std::string &before, const char *what) const
    {
        ++leaves;
        if ((before == fileOf(config)) == unused(name))
            return;
        printf("%s is %s\n", name.c_str(), unused(name) ? "in the file, so it is used" : what);
        ++lost;
    }

    template <class T> void operator()(T &value, const char *name) const { leaf(value, path + name); }

    template <size_t N> void leaf(char (&text)[N], const std::string &name) const
    {
        const std::string old(text, N);
        // The rest of a sensor unit is for the longer texts of older files.
        const size_t room = std::is_same_v<char[N], decltype(SensorInfo::unit)> && name.find("sensor[") == 0 && name.find(".unit") != name.npos ? unitBytes : N - 1;
        if (!room) // The string of a feature that this build does not have holds no text.
        {
            if (!unused(name))
            {
                printf("%s holds no text\n", name.c_str());
                ++lost;
            }
            return;
        }
        memset(text, 'q', room);
        text[room] = 0;
        const std::string before = fileOf(config);
        text[room - 1] = 'r'; // The last letter that has room.
        compare(name, before, "not in the file, or cut");
        old.copy(text, N);
    }
    template <class T, size_t N> void leaf(T (&list)[N], const std::string &name) const
    {
        for (size_t i = 0; i < N; ++i)
            leaf(list[i], name + "[" + std::to_string(i) + "]");
    }
    template <class T> void leaf(T &value, const std::string &name) const
    {
        if constexpr (std::is_class_v<T>)
            members(value, Visitor{name + "."});
        else
        {
            const std::string before = fileOf(config);
            const T old = value;
            if constexpr (std::is_same_v<T, bool>)
                value = !value;
            else if constexpr (std::is_enum_v<T>)
                value = static_cast<T>(static_cast<int>(value) ? 0 : 1);
            else
                value = value ? 0 : 1;
            compare(name, before, "not in the file");
            value = old;
        }
    }
};

// Puts another value into the draft that the page would take.
static bool change(const Group &group, unsigned index, uint8_t *draft)
{
    const Field &field = group.fields[index];
    const std::vector<uint8_t> before(draft, draft + maxDraft);
    const auto takes = [&](const Value &value) {
        const bool good = assign(field, draft, value) == Issue::None && check(group, index, draft) == Issue::None &&
                          memcmp(draft, before.data(), maxDraft) != 0;
        if (!good)
            memcpy(draft, before.data(), maxDraft);
        return good;
    };
    Value value;
    if (field.kind == Kind::Text || field.kind == Kind::Secret)
    {
        value.type = Value::Type::Text;
        const std::string longest(field.size - 1, '7');
        for (const char *text : {longest.c_str(), "0123456789ABCDEF0123456789ABCDEF", "HS5TQA", "HS5TQA-12", "10.1.2.3", "10.1.2.3/32", "/>", "4321", "654321",
                                 "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="})
        {
            value.text = text;
            if (takes(value))
                return true;
        }
        return false;
    }
    value.type = field.kind == Kind::Flag ? Value::Type::Flag : Value::Type::Number;
    const Limits limits = limitsOf(group, index, draft);
    std::vector<double> numbers{limits.max, limits.min, field.max, field.min, 0, 1, 2, 5};
    for (unsigned i = 0; i < limits.options.count; ++i)
        numbers.push_back(limits.options.items[i].value);
    for (const double number : numbers)
    {
        value.number = number;
        if (takes(value))
            return true;
    }
    return false;
}

// What a page stores must be the same after a restart.
static void restartWith(const LiveGroup &in, unsigned row, unsigned index)
{
    const Field &field = in.group.fields[index];
    const auto live = [&](Configuration &settings) { return reinterpret_cast<char *>(&settings) + in.offset + row * in.rowSize; };
    alignas(8) uint8_t draft[maxDraft]{}, wanted[maxDraft]{}, after[maxDraft]{};
    const std::unique_ptr<Configuration> changed(new Configuration(config)), loaded(new Configuration{});
    readLive(in.group, live(*changed), draft, row);
    const std::string name = std::string(in.key) + (in.rows ? "/" + std::to_string(row + 1) : "") + " " + field.key;
    ++leaves;
    if (!change(in.group, index, draft))
    {
        printf("%s: this test has no other value for it\n", name.c_str());
        ++lost;
        return;
    }
    writeLive(in.group, live(*changed), draft, row);
    readLive(in.group, live(*changed), wanted, row);
    LITTLEFS = {};
    assert(saveConfiguration("/default.cfg", *changed) && loadConfiguration("/default.cfg", *loaded));
    readLive(in.group, live(*loaded), after, row);
    if (field.store == Store::Chars ? !strncmp(reinterpret_cast<char *>(wanted) + field.offset, reinterpret_cast<char *>(after) + field.offset, field.size)
                                    : numberOf(field, wanted) == numberOf(field, after))
        return;
    if (field.store == Store::Chars)
        printf("%s is another text after a restart\n", name.c_str());
    else
        printf("%s: %.9g is %.9g after a restart\n", name.c_str(), numberOf(field, wanted), numberOf(field, after));
    ++lost;
}

// The settings can come from a board with more controllers, or from AT.
static void missingControllers()
{
    Configuration settings = config;
    settings.i2c1_enable = settings.uart2_enable = true;
    settings.i2c1_sda_pin = settings.i2c1_sck_pin = 1;
    settings.i2c1_freq = 100000;
    LITTLEFS = {};
    assert(saveConfiguration("/default.cfg", settings) && loadConfiguration("/default.cfg", settings));
    assert(settings.uart2_enable == (SOC_UART_NUM > 2) && settings.i2c1_enable == (SOC_I2C_NUM > 1));
    assert(settings.i2c1_sda_pin == (SOC_I2C_NUM > 1) && settings.i2c1_sck_pin == (SOC_I2C_NUM > 1));
    assert(settings.i2c1_freq == (SOC_I2C_NUM > 1 ? 100000u : 0u));
}

int main()
{
    defaultConfig(config);
    missingControllers();
    members(config, Visitor{});
    assert(leaves > 600); // Nothing went wrong with the list of the members.
    for (const LiveGroup &in : liveGroups())
        for (unsigned row = 0; row < (in.rows ? in.rows : 1); ++row)
            for (unsigned index = 0; index < in.group.count; ++index)
                restartWith(in, row, index);
    if (lost)
        printf("%u of %u settings\n", lost, leaves);
    return lost != 0;
}
