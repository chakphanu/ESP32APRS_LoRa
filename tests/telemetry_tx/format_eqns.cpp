#include "aprs/telemetry_frame.h"
#include "aprs/tx.h"

#include <array>
#include <cassert>
#include <limits>
#include <string>

using namespace fw::aprs;

bool telemetryEqnsRoundtrip(const char *eqns, const float (&expectedEqns)[5][3]);

void testEqnsPrecision()
{
    const TelemetryAddress address{"N0CALL", 15, 0, {}, {}};
    const std::string header = "N0CALL-15>APE32L::N0CALL-15:EQNS.";
    constexpr size_t capacity = sizeof(txQueueType::Info);
    std::array<char, capacity + 2> storage;
    storage.fill('X');
    char *out = storage.data() + 1;
    float coefficients[5][3] = {
        {0, 1, 0}, {0.010f, 1000.123f, -1000.5f},
        {9999, -9999, 0.001f}, {-0.001f, 0.125f, -8.25f},
        {0.5f, 2, -3}
    };
    const auto format = [&](size_t cap) { return formatTelemetryEqns(address, coefficients, out, cap); };
    const auto checkWire = [&](const std::string &expected)
    {
        assert(format(capacity) == expected.size());
        assert(out == expected);
        assert(storage.front() == 'X' && storage.back() == 'X');
    };

    checkWire(header + "0,1,0,0.010,1000.123,-1000.500,9999,-9999,0.001,-0.001,0.125,-8.250,0.500,2,-3 ");
    assert(telemetryEqnsRoundtrip(out, coefficients));

    // JSON reload can move a decimal coefficient to an adjacent float.
    coefficients[0][0] = -10.12299919f;
    coefficients[0][1] = 0.0004999999655f;
    coefficients[0][2] = -0.0f;
    coefficients[1][0] = 0.009999999f;
    const std::string reloaded =
        header + "-10.123,0.0005,-0,0.010,1000.123,-1000.500,9999,-9999,0.001,-0.001,0.125,-8.250,0.500,2,-3 ";
    checkWire(reloaded);
    assert(format(reloaded.size() + 1) == reloaded.size());
    assert(out == reloaded);

    // Cover the decimal grid used by the Web forms across float spacing changes.
    const int fractionalSteps[] = {1, 2, 4, 5, 9, 10, 11, 40, 50, 100, 125, 999, 1000, 5001, 99999};
    for (int integral : {0, 1, 10, 99, 512, 1000, 4096, 8192, 9998})
    {
        for (int sign : {1, -1})
        {
            for (size_t i = 0; i < 15; ++i)
                coefficients[i / 3][i % 3] = sign * (integral + fractionalSteps[i] / 100000.0);
            assert(format(capacity) > 0);
            assert(telemetryEqnsRoundtrip(out, coefficients));
        }
    }
    assert(storage.front() == 'X' && storage.back() == 'X');

    // Out-of-grid values may be rounded to five decimals if they remain nonzero.
    for (auto &row : coefficients)
    {
        row[0] = 0;
        row[1] = 1;
        row[2] = 0;
    }
    coefficients[0][0] = 1.234567f;
    coefficients[0][1] = -1.234567f;
    coefficients[0][2] = 0.000006f;
    coefficients[1][0] = -0.000006f;
    coefficients[1][1] = 10000.125f;
    checkWire(header + "1.23457,-1.23457,0.00001,-0.00001,10000.125,0,0,1,0,0,1,0,0,1,0 ");

    // A failure after writing the preceding coefficients must invalidate the line.
    for (float invalid : {0.000001f, -0.000001f, std::numeric_limits<float>::denorm_min(),
                          std::numeric_limits<float>::quiet_NaN(),
                          -std::numeric_limits<float>::infinity()})
    {
        coefficients[4][2] = invalid;
        assert(format(capacity) == 0);
        assert(!out[0] && storage.front() == 'X' && storage.back() == 'X');
        coefficients[4][2] = 0;
        checkWire(header + "1.23457,-1.23457,0.00001,-0.00001,10000.125,0,0,1,0,0,1,0,0,1,0 ");
    }

    // Reuse the same output after a long line and a one-byte capacity shortfall.
    for (auto &row : coefficients)
    {
        row[0] = 0;
        row[1] = 1;
        row[2] = 0;
    }
    const std::string identity = header + "0,1,0,0,1,0,0,1,0,0,1,0,0,1,0 ";
    out[identity.size()] = 'X';
    assert(format(identity.size()) == 0);
    assert(!out[0] && out[identity.size()] == 'X');
    assert(format(identity.size() + 1) == identity.size());
    assert(out == identity && telemetryEqnsRoundtrip(out, coefficients));
}
