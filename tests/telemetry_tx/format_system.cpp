#include "aprs/telemetry_frame.h"
#include "aprs/tx.h"

#include <array>
#include <cassert>
#include <cmath>
#include <limits>
#include <string>

using namespace fw::aprs;

void testSystemFormatter()
{
    const TelemetryAddress address{"N0CALL", 1, 13,
        "TEST01-1,TEST02-1,TEST03-1,TEST04-1,TEST05-1,TEST06-1,TEST07-1,TEST08-1", {}};
    const std::string dataHeader = "N0CALL-1>APE32L,TEST01-1,TEST02-1,TEST03-1,TEST04-1,TEST05-1,TEST06-1,TEST07-1,TEST08-1:";
    const std::string header = dataHeader + ":N0CALL-1 :";
    constexpr size_t capacity = sizeof(txQueueType::Info);
    std::array<char, capacity + 2> storage;
    char *out = storage.data() + 1;

    const auto checkFormat = [&](const std::string &expected, auto format)
    {
        for (size_t cap : {size_t(0), size_t(1), expected.size(), expected.size() + 1, capacity})
        {
            storage.fill('X');
            const size_t length = format(out, cap);
            if (cap > expected.size())
            {
                assert(length == expected.size());
                assert(out == expected);
            }
            else
            {
                assert(length == 0);
                if (cap) assert(out[0] == '\0');
            }
            assert(storage.front() == 'X' && out[cap] == 'X');
        }
        assert(format(nullptr, capacity) == 0);
    };

    std::string_view labels[13] = {
        "123456789", "ABCDEFGHI", "123456789", "ABCDEFGHI", "123456789",
        "ABCDEFGHI", "123456789", "ABCDEFGHI", "123456789", "ABCDEFGHI",
        "123456789", "ABCDEFGHI", "123456789"
    };
    checkFormat(header + "PARM.123456789,ABCDEFGHI,123456789,ABCDEFGHI,123456789,ABCDEFGHI,123456789,ABCDEFGHI,123456789,ABCDEFGHI,123456789,ABCDEFGHI,123456789 ",
        [&](char *p, size_t cap) { return formatTelemetryLabels(address, false, labels, p, cap); });

    std::string_view units[13] = {
        "1234567", "ABCDEFG", "1234567", "ABCDEFG", "1234567",
        "ABCDEFG", "1234567", "ABCDEFG", "1234567", "ABCDEFG",
        "1234567", "ABCDEFG", "1234567"
    };
    checkFormat(header + "UNIT.1234567,ABCDEFG,1234567,ABCDEFG,1234567,ABCDEFG,1234567,ABCDEFG,1234567,ABCDEFG,1234567,ABCDEFG,1234567 ",
        [&](char *p, size_t cap) { return formatTelemetryLabels(address, true, units, p, cap); });

    labels[0] = "";
    labels[3] = "";
    labels[12] = "";
    checkFormat(header + "PARM.,ABCDEFGHI,123456789,,123456789,ABCDEFGHI,123456789,ABCDEFGHI,123456789,ABCDEFGHI,123456789,ABCDEFGHI, ",
        [&](char *p, size_t cap) { return formatTelemetryLabels(address, false, labels, p, cap); });

    float coeff[5][3] = {
        {0, -1000.5f, 2}, {-0.5f, 0.010f, 0.0004f}, {0, 1, 0},
        {-20, 0.25f, -0.125f}, {0, 1, 0}
    };
    const auto eqns = [&](char *p, size_t cap) { return formatTelemetryEqns(address, coeff, p, cap); };
    const std::string expectedEqns = header + "EQNS.0,-1000.500,2,-0.500,0.010,0.0004,0,1,0,-20,0.250,-0.125,0,1,0 ";
    checkFormat(expectedEqns, eqns);

    for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()})
    {
        coeff[4][2] = bad;
        assert(eqns(out, capacity) == 0 && out[0] == '\0');
        coeff[4][2] = 0;
        assert(eqns(out, capacity) == expectedEqns.size() && out == expectedEqns);
    }

    for (auto &channel : coeff)
        for (auto &value : channel)
            value = std::numeric_limits<float>::max();
    assert(eqns(out, capacity) == 0 && out[0] == '\0');

    checkFormat(header + "BITS.10000000,123456789012345678901234 ",
        [&](char *p, size_t cap) { return formatTelemetryBits(address, 0x01, "123456789012345678901234", p, cap); });
    checkFormat(header + "BITS.01101001, ",
        [&](char *p, size_t cap) { return formatTelemetryBits(address, 0x96, "", p, cap); });

    const uint8_t values[5] = {0, 1, 9, 100, 255};
    checkFormat(dataHeader + "T#999,000,001,009,100,255,10111111",
        [&](char *p, size_t cap) { return formatTelemetryData(address, 999, values, 3, 1, p, cap); });
    checkFormat(dataHeader + "T#000,000,001,009,100,255,01010101",
        [&](char *p, size_t cap) { return formatTelemetryData(address, 0, values, 0x55, 0, p, cap); });
    assert(formatTelemetryData(address, 1000, values, 0, 0, out, capacity) == 0 && out[0] == '\0');
}
