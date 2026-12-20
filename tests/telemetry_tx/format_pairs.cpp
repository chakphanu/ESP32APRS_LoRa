#include "aprs/encoding.h"
#include "parse_aprs.h"

#include <array>
#include <cassert>
#include <cstring>
#include <string>

using namespace fw::aprs;

static unsigned readPair(const char *pair)
{
    assert(pair[0] >= '!' && pair[0] <= '{');
    assert(pair[1] >= '!' && pair[1] <= '{');
    return (pair[0] - 33) * 91 + pair[1] - 33;
}

static void parseFrame(const std::string &line, pbuf_t &frame)
{
    assert(line.size() < sizeof(frame.data));
    strcpy(frame.data, line.c_str());
    frame.packet_len = line.size();
    frame.buf_len = sizeof(frame.data);
    frame.srccall_end = strchr(frame.data, '>');
    const char *colon = strchr(frame.data, ':');
    const char *comma = strchr(frame.srccall_end, ',');
    frame.dstcall_end = comma && comma < colon ? comma : colon;
    const char *dash = strchr(frame.srccall_end, '-');
    frame.dstcall_end_or_ssid = dash && dash < frame.dstcall_end ? dash : frame.dstcall_end;
    frame.info_start = colon + 1;
    ParseAPRS parser;
    assert(parser.parse_aprs(&frame));
}

static void checkDecode(const char *encoded, uint16_t sequence, const uint16_t *values, size_t count)
{
    const std::string line = std::string("W1AW>APRS:!4903.50N/07201.75W>comment") + encoded;
    pbuf_t frame{};
    parseFrame(line, frame);
    assert(frame.flags & F_B91TLM);
    assert(frame.telemetry.seq == sequence && frame.b91_ch == count && !frame.b91_bits);
    for (size_t i = 0; i < count; ++i)
        assert(frame.telemetry.val[i] == values[i]);
}

bool telemetryEqnsRoundtrip(const char *eqns, const float (&expectedEqns)[5][3])
{
    pbuf_t frame{};
    parseFrame(eqns, frame);
    if (!(frame.flags & F_EQNS))
        return false;
    for (size_t i = 0; i < 5; ++i)
        for (size_t j = 0; j < 3; ++j)
            if (frame.tlm_eqns.val[i * 3 + j] != expectedEqns[i][j])
                return false;
    return true;
}

void checkPositionDefinitionRoundtrip(const char *eqns, const char *comment, uint16_t sequence,
                                      const uint16_t *values, size_t count,
                                      const float (&expectedEqns)[5][3])
{
    assert(telemetryEqnsRoundtrip(eqns, expectedEqns));
    checkDecode(comment, sequence, values, count);
}

void checkPositionLabels(const char *line, bool units, const char *first, const char *second)
{
    // Empty fields are checked on the wire until the receive parser preserves them.
    pbuf_t frame{};
    parseFrame(line, frame);
    assert(frame.flags & (units ? F_UNIT : F_PARM));
    if (units)
    {
        assert(!strcmp(frame.tlm_unit.val[0], first));
        assert(!strcmp(frame.tlm_unit.val[1], second));
    }
    else
    {
        assert(!strcmp(frame.tlm_parm.val[0], first));
        assert(!strcmp(frame.tlm_parm.val[1], second));
    }
}

void testBase91Encoder()
{
    static_assert(telemetryBase91Capacity == 15);
    const uint16_t values[] = {1472, 1564, 1656, 1748, 1840};
    const std::string known = "|ss1122334455";
    std::array<char, telemetryBase91Capacity + 2> storage;
    constexpr char canary = 'X';
    char *out = storage.data() + 1;
    for (size_t count = 1; count <= telemetryBase91Channels; ++count)
    {
        const std::string expected = known.substr(0, 3 + count * 2) + '|';
        for (size_t capacity : {size_t(0), size_t(1), expected.size(), expected.size() + 1, telemetryBase91Capacity})
        {
            storage.fill(canary);
            const size_t length = encodeTelemetryBase91(7544, values, count, out, capacity);
            if (capacity > expected.size())
            {
                assert(length == expected.size() && out == expected);
                checkDecode(out, 7544, values, count);
            }
            else
            {
                assert(length == 0);
                if (capacity) assert(out[0] == '\0');
            }
            assert(storage.front() == canary && out[capacity] == canary);
        }
    }

    storage.fill(canary);
    for (uint16_t n = 0; n <= 8280; ++n)
    {
        const uint16_t v = 8280 - n;
        assert(encodeTelemetryBase91(n, &v, 1, out, telemetryBase91Capacity) == 6);
        assert(out[0] == '|' && out[5] == '|' && out[6] == '\0');
        assert(readPair(out + 1) == n && readPair(out + 3) == v);
    }

    const uint16_t bounds[] = {0, 90, 91, 8280, 0};
    const unsigned char expected[] = {0x7c, 0x21, 0x22, 0x21, 0x21, 0x21, 0x7b,
                                      0x22, 0x21, 0x7b, 0x7b, 0x21, 0x21, 0x7c};
    assert(encodeTelemetryBase91(1, bounds, 5, out, telemetryBase91Capacity) == sizeof(expected));
    assert(!memcmp(out, expected, sizeof(expected)) && out[sizeof(expected)] == '\0');
    checkDecode(out, 1, bounds, 5);
    assert(encodeTelemetryBase91(0, bounds, 1, out, telemetryBase91Capacity) == 6);
    assert(!strcmp(out, "|!!!!|"));
    assert(encodeTelemetryBase91(0, bounds, 1, out, 6) == 0 && !out[0]);
    assert(encodeTelemetryBase91(8280, bounds, 1, out, telemetryBase91Capacity) == 6);
    assert(!strcmp(out, "|{{!!|"));
    checkDecode(out, 8280, bounds, 1);

    const uint16_t invalid[] = {1, 8281};
    const auto checkFailure = [&](uint16_t sequence, const uint16_t *samples, size_t count)
    {
        storage.fill(canary);
        assert(encodeTelemetryBase91(sequence, samples, count, out, telemetryBase91Capacity) == 0);
        assert(out[0] == '\0');
        for (size_t i = 1; i <= telemetryBase91Capacity; ++i)
            assert(out[i] == canary);
    };
    checkFailure(8281, bounds, 1);
    checkFailure(0, bounds, 0);
    checkFailure(0, bounds, 6);
    checkFailure(0, nullptr, 1);
    checkFailure(0, invalid, 2);
    assert(encodeTelemetryBase91(0, bounds, 1, nullptr, telemetryBase91Capacity) == 0);
    assert(storage.front() == canary && storage.back() == canary);
}
