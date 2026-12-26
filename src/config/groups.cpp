#include "core/features.h"
#include "core/table.h"
#include "config/groups.h"

#include "config.h"
#include "config/wiring.h"
#include "settings/groups.h"
#include "settings/ports.h"
#include "display/present.h"
#include <cstring>

namespace fw::settings {
namespace {

#define AT(member) offsetof(Configuration, member)

// A row of the list has a group, also the marker of a section.
constexpr LiveGroup from(bool have) { return {fw::table::marker(have), radioGroup, 0}; }

constexpr LiveGroup allGroups[] = {
    {"radio", radioGroup, AT(rf)},
    from(fw::feature::rf2),
    {"radio2", radioGroup, AT(rf1)},
    from(true),
    {"transmit", transmitGroup, AT(tx_timeslot)},
    {"server", serverGroup, AT(aprs_port)},
    {"weather", weatherGroup, AT(wx_en)},
    {"weather_sources", weatherSourcesGroup, 0},
    {"sensor", sensorGroup, AT(sensor), SENSOR_NUMBER, sizeof(SensorInfo)},
    {"igate", igateGroup, 0},
    {"igate_beacon", igateBeaconGroup, 0},
    {"igate_channel", channelGroup, AT(igate_tlm_avg), channelCount},
    {"rf_to_inet", uplinkFilterGroup, AT(rf2inetFilter)},
    {"inet_to_rf", filterGroup, AT(inet2rfFilter)},
    {"digi", digiGroup, 0},
    {"digi_beacon", digiBeaconGroup, 0},
    {"digi_channel", channelGroup, AT(digi_tlm_avg), channelCount},
    {"digi_filter", filterGroup, AT(digiFilter)},
    {"tracker", trackerGroup, 0},
    {"tracker_position", trackerPositionGroup, 0},
    {"tracker_channel", channelGroup, AT(trk_tlm_avg), channelCount},
    {"telemetry", telemetryGroup, 0},
    {"telemetry_number", telemetryNumberGroup, 0, telemetryNumbers},
    {"telemetry_bit", telemetryBitGroup, 0, telemetryBits},
    {"wifi", wifiGroup, 0},
    {"wifi_station", wifiStationGroup, AT(wifi_sta), 5, sizeof(wifiSTA)},
    {"wifi_own", wifiOwnGroup, 0},
    from(fw::feature::vpn),
    {"vpn", vpnGroup, 0},
    from(fw::feature::mqtt),
    {"mqtt", mqttGroup, 0},
    {"mqtt_topics", mqttTopicsGroup, 0},
    from(fw::feature::syslog),
    {"syslog", syslogGroup, 0},
    from(fw::feature::bluetooth),
    {"bluetooth", bluetoothGroup, 0},
    from(true),
    {"gnss", gnssGroup, 0},
    {"radio_pins", radioPinsGroup, AT(rf)},
    from(fw::feature::rf2),
    {"radio2_pins", radio2PinsGroup, AT(rf1)},
    from(true),
    {"wiring", wiringGroup, 0},
    {"uart", uartGroup, 0, uartCount},
    {"i2c", i2cGroup, 0, i2cCount},
    {"commands", commandsGroup, 0},
    {"message", messageGroup, 0},
    {"tnc", tncGroup, 0},
    {"modbus", modbusGroup, 0},
    from(fw::feature::pppos),
    {"modem", modemGroup, 0},
    from(true),
    {"device", deviceGroup, 0},
    {"web_login", loginGroup, 0},
    {"web", webGroup, 0},
    {"clock", clockGroup, 0},
    {"own_path", ownPathGroup, AT(path), ownPaths, sizeof(Configuration::path[0])},
    {"power", powerGroup, 0},
    {"wait", waitGroup, AT(pwr_sleep_activate)},
    from(fw::feature::logFile),
    {"log", logGroup, AT(log)},
    from(fw::display::present),
    {"display", displayGroup, 0},
    {"display_filter", filterGroup, AT(dispFilter)},
    from(true),
};
constexpr auto groups = fw::table::kept<allGroups>();

#undef AT

} // namespace

LiveGroups liveGroups()
{
    return {groups.data(), groups.data() + groups.size()};
}

static size_t fieldOffset(const LiveGroup &in, unsigned index, unsigned row)
{
    return size_t(in.offset) + row * in.rowSize + liveOffset(in.group, index, row);
}

bool isHostField(size_t offset)
{
    for (const LiveGroup &in : liveGroups())
    {
        if (in.group.read)
            continue;
        for (unsigned i = 0; i < in.group.count; ++i)
            if (in.group.fields[i].traits & Host)
                for (unsigned row = 0; row < (in.rows ? in.rows : 1); ++row)
                    if (fieldOffset(in, i, row) == offset)
                        return true;
    }
    return false;
}

bool isWired(const LiveGroup &in, unsigned index, unsigned row)
{
    // With a read() of its own a group is not laid out like the configuration.
    return !in.group.read && isWired(fieldOffset(in, index, row));
}

namespace {

const char *sideOf(const LiveGroup &in, const Configuration &config, unsigned row)
{
    return reinterpret_cast<const char *>(&config) + in.offset + row * in.rowSize;
}

template <typename Look> void eachRow(Look look)
{
    for (const LiveGroup &in : liveGroups())
        for (unsigned row = 0; row < (in.rows ? in.rows : 1); ++row)
            look(in, row);
}

// Whether both drafts have the same value.
bool same(const Field &field, const void *a, const void *b)
{
    if (field.store != Store::Chars)
        return numberOf(field, a) == numberOf(field, b);
    size_t sizeA, sizeB;
    const char *const textA = textOf(field, a, sizeA), *const textB = textOf(field, b, sizeB);
    return sizeA == sizeB && !std::memcmp(textA, textB, sizeA);
}

} // namespace

unsigned checkSettings(const Configuration &config, void (*found)(const Refused &))
{
    unsigned count = 0;
    eachRow([&](const LiveGroup &in, unsigned row) {
        alignas(8) uint8_t draft[maxDraft];
        readLive(in.group, sideOf(in, config, row), draft, row);
        for (unsigned i = 0; i < in.group.count; ++i)
            if (const Issue issue = check(in.group, i, draft); issue != Issue::None)
            {
                found({in, static_cast<uint8_t>(row), in.group.fields[i], issue});
                ++count;
            }
    });
    return count;
}

unsigned checkChange(const Configuration &before, const Configuration &now, void (*found)(const Refused &, void *context), void *context)
{
    unsigned count = 0;
    eachRow([&](const LiveGroup &in, unsigned row) {
        alignas(8) uint8_t draft[maxDraft], old[maxDraft];
        readLive(in.group, sideOf(in, now, row), draft, row);
        readLive(in.group, sideOf(in, before, row), old, row);
        for (unsigned i = 0; i < in.group.count; ++i)
        {
            const Issue issue = check(in.group, i, draft);
            if (issue == Issue::None || (same(in.group.fields[i], draft, old) && check(in.group, i, old) != Issue::None))
                continue;
            found({in, static_cast<uint8_t>(row), in.group.fields[i], issue}, context);
            ++count;
        }
    });
    return count;
}

bool takeForm(const Configuration &before, Configuration &now)
{
    bool good = true;
    eachRow([&](const LiveGroup &in, unsigned row) {
        alignas(8) uint8_t draft[maxDraft], sent[maxDraft];
        readLive(in.group, sideOf(in, before, row), draft, row);
        readLive(in.group, sideOf(in, now, row), sent, row);
        bool text = false;
        for (unsigned i = 0; i < in.group.count; ++i)
        {
            const Field &field = in.group.fields[i];
            if (same(field, draft, sent))
                continue;
            Value value{field.kind == Kind::Flag ? Value::Type::Flag : Value::Type::Number};
            if (field.store == Store::Chars)
            {
                size_t length;
                value = {Value::Type::Text, 0, textOf(field, sent, length)};
                text = true;
                if (length == field.size)
                {
                    good = false; // It has no end.
                    continue;
                }
            }
            else
                value.number = numberOf(field, sent);
            good = assign(field, draft, value) == Issue::None && good;
        }
        if (text && good)
            writeLive(in.group, const_cast<char *>(sideOf(in, now, row)), draft, row);
    });
    return good;
}

} // namespace fw::settings
