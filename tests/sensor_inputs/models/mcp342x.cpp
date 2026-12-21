#include "commands.h"
#include "devices.h"
#include <MCP342x.h>
#include <cstring>

namespace sensor_test {
namespace {
constexpr int address = 0x68;

void probe()
{
    receive(0, address, {0}, -1);
}

void convert(uint8_t channel, int32_t raw)
{
    const uint8_t command = 0x8c | (channel << 5);
    const uint8_t status = command & 0x7f;
    const auto bits = static_cast<uint32_t>(raw);
    send(0, address, {command});
    receive(0, address, {uint8_t(bits >> 16), uint8_t(bits >> 8), uint8_t(bits), status}, 266);
}

bool oneReset()
{
    size_t calls = 0;
    for (const auto &event : events) {
        if (std::strcmp(event.kind, "mcp.reset")) continue;
        if (event.bus != 0 || !event.locked) return false;
        ++calls;
    }
    return calls == 1;
}

bool firstProbeAfterReset()
{
    for (size_t i = 0; i + 3 < events.size(); ++i) {
        if (std::strcmp(events[i].kind, "mcp.reset")) continue;
        return !std::strcmp(events[i + 1].kind, "give") &&
               !std::strcmp(events[i + 2].kind, "take") &&
               !std::strcmp(events[i + 3].kind, "i2c.receive") &&
               events[i + 2].time == events[i + 1].time + 1;
    }
    return false;
}

bool afterReset()
{
    io_hook = [](const char *point, int) {
        if (!std::strcmp(point, "mcp.reset")) Wire.mutex.available = false;
    };
    initialize(true);
    if (sampleRow(0) || sen[0].visable || !oneReset()) return false;
    io_hook = nullptr;
    Wire.mutex.available = true;
    probe();
    initialize(true);
    convert(2, 123);
    return sampleRow(0) && sen[0].sample == 123 && oneReset();
}

bool lossDuringConversion(bool restart)
{
    const auto before = sen[0];
    send(0, address, {0xcc});
    const auto sent = expected.size();
    if (restart) {
        afterRelease = [](int bus) {
            if (completed == expected.size()) recoverController(bus);
        };
    } else {
        io_hook = [](const char *point, int) {
            if (!std::strcmp(point, "i2c.send")) Wire.mutex.available = false;
        };
    }
    const bool ok = sampleRow(0);
    afterRelease = nullptr;
    io_hook = nullptr;
    Wire.mutex.available = true;
    if (ok || completed != sent || sen[0].sample != before.sample ||
        sen[0].counter != before.counter || sen[0].timeTick != millis() + 30000)
        return false;
    if (restart) probe();
    convert(2, -12345);
    return sampleRow(0) && sen[0].sample == -12345 && oneReset();
}
} // namespace

bool testMcp(const std::string &test)
{
    if (test == "mcp_late_enable") initialize(true);
    setupRow(0, PORT_MCP342x_I2C0, 2, 1);
    if (test == "mcp_late_enable") {
        probe();
        convert(2, 0);
        if (!sampleRow(0) || !sen[0].visable || sen[0].sample != 0) return false;
        for (const auto &e : events)
            if (!std::strcmp(e.kind, "mcp.reset")) return false;
        return true;
    }
    if (test == "mcp_reset_nack") MCP342x::resetStatus = 2;
    if (test == "mcp_busy_after_reset") return afterReset();
    if (test == "mcp_missing") {
        receive(0, address, {}, -1, 1);
        initialize(true);
        receive(0, address, {}, -1, 1);
        if (sampleRow(0) || sen[0].visable || !complete() || !firstProbeAfterReset())
            return false;
        probe();
        convert(2, 123);
        return sampleRow(0) && sen[0].sample == 123 && oneReset();
    }

    probe();
    initialize(true);
    if (!complete() || !oneReset() || !firstProbeAfterReset()) return false;
    if (test == "mcp_channels") {
        constexpr int32_t samples[] = {131071, 0, -131072, -12345};
        for (int channel = 0; channel < 4; ++channel) {
            config.sensor[0].address = channel;
            convert(channel, samples[channel]);
            if (!sampleRow(0) || !sen[0].visable || sen[0].sample != samples[channel])
                return false;
        }
        return oneReset();
    }
    if (test == "mcp_wait") {
        now_ms = 4294965; // The microsecond clock wraps during conversion.
        send(0, address, {0xcc});
        receive(0, address, {0, 0, 0, 0xcc}, 266);
        receive(0, address, {0, 0, 0}, 1, 4);
        // The previous channel is ready but cannot satisfy this request.
        receive(0, address, {0, 0, 0, 0x2c}, 1);
        receive(0, address, {0xff, 0xff, 0xff, 0x4c}, 1);
        return sampleRow(0) && sen[0].sample == -1 && oneReset();
    }
    convert(2, 123);
    if (!sampleRow(0) || sen[0].sample != 123 || !sen[0].visable) return false;
    if (test == "mcp_probe" || test == "mcp_reset_nack") return oneReset();
    if (test == "mcp_epoch" || test == "mcp_contended")
        return lossDuringConversion(test == "mcp_epoch");
    if (test == "mcp_timeout") {
        auto previous = sen[0];
        send(0, address, {0xcc});
        for (int ms = 266; ms < 1000; ++ms)
            receive(0, address, {0x00, 0x01, 0x23, 0xcc}, ms == 266 ? 266 : 1);
        if (sampleRow(0) || !complete()) return false;
        previous.timeTick = millis() + 30000;
        if (!sameRuntime(sen[0], previous)) return false;
        probe();
        convert(2, 42);
        return sampleRow(0) && sen[0].sample == 42 && oneReset();
    }
    if (test == "mcp_wake") {
        fw::sensor::invalidateI2cDevices();
        probe();
        convert(2, -42);
        return sampleRow(0) && sen[0].sample == -42 && oneReset();
    }
    return false;
}
} // namespace sensor_test
