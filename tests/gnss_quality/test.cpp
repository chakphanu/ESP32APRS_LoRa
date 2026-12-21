#include "gnss/quality.h"
#include "quality_internal.h"

#include <TinyGPS++.h>
#include <freertos/portmacro.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

using fw::gnss::FixQuality;
using fw::gnss::fixQuality;
using fw::gnss::updateFixQuality;

static_assert(sizeof(FixQuality) == 8, "Expected two 32-bit fields");

namespace {

TinyGPSPlus gps;
TinyGPSCustom custom(gps, "BDGGA", 7);

bool encodeByte(char c)
{
    if (!gps.encode(c))
        return false;
    updateFixQuality(gps);
    return true;
}

std::string sentence(const std::string &body, bool checksumValid = true)
{
    unsigned checksum = 0;
    for (char c : body)
        checksum ^= static_cast<unsigned char>(c);
    if (!checksumValid)
        checksum ^= 1;
    char suffix[6];
    std::snprintf(suffix, sizeof(suffix), "*%02X\r\n", checksum);
    return "$" + body + suffix;
}

bool matches(FixQuality quality, uint32_t satellites, int32_t hdopHundredths)
{
    return quality.satellites == satellites && quality.hdopHundredths == hdopHundredths;
}

void check(uint32_t satellites, int32_t hdopHundredths)
{
    const auto quality = fixQuality();
    assert(matches(quality, satellites, hdopHundredths));
    assert(quality.hdop() == hdopHundredths / 100.0);
}

std::string gga(const char *talker, unsigned sat, const char *hdop)
{
    char body[100];
    std::snprintf(body, sizeof(body), "%sGGA,123519,4807.038,N,01131.000,E,1,%02u,%s,545.4,M,46.9,M,,",
                  talker, sat, hdop);
    return sentence(body);
}

// Inspect the snapshot before and after each encoded byte, including the
// final checksum digit, CR that commits the sentence, and trailing LF.
void checkPublication(const std::string &frame, bool valid, bool updatesQuality,
                      FixQuality expected)
{
    const auto before = fixQuality();
    unsigned accepted = 0;
    unsigned published = 0;
    for (char c : frame)
    {
        const unsigned count = mockCriticalEntries.load();
        const bool complete = encodeByte(c);
        const unsigned delta = mockCriticalEntries.load() - count;
        assert(delta == unsigned(complete && updatesQuality));
        published += delta;
        if (complete)
        {
            assert(c == '\r');
            ++accepted;
            assert(!gps.satellites.isUpdated() && !gps.hdop.isUpdated());
        }
        const auto quality = accepted && updatesQuality ? expected : before;
        check(quality.satellites, quality.hdopHundredths);
    }
    assert(accepted == unsigned(valid));
    assert(published == unsigned(updatesQuality && valid));
    assert(!gps.satellites.isUpdated() && !gps.hdop.isUpdated());
    check(expected.satellites, expected.hdopHundredths);
}

void checkConcurrentSnapshots()
{
    const auto a = gga("GP", 8, "0.90");
    const auto b = gga("GN", 14, "34.56");
    checkPublication(a, true, true, {8, 90});

    std::atomic<unsigned> ready{0};
    std::atomic<unsigned> seenNewPair{0};
    std::atomic<bool> done{false};
    unsigned reads[2]{};
    auto read = [&](unsigned index) {
        // Every reader samples the published pair before allowing writes.
        bool observedNewPair = false;
        do
        {
            const auto quality = fixQuality();
            assert(matches(quality, 8, 90) || matches(quality, 14, 3456));
            if (!observedNewPair && matches(quality, 14, 3456))
            {
                observedNewPair = true;
                ++seenNewPair;
            }
            ++reads[index];
            if (reads[index] == 1)
                ++ready;
        } while (!done.load());
    };

    std::thread first(read, 0);
    std::thread second(read, 1);
    while (ready.load() != 2)
        std::this_thread::yield();

    constexpr unsigned frames = 20000;
    unsigned accepted = 0;
    for (unsigned i = 0; i < frames; ++i)
    {
        for (char c : (i % 2 == 0 ? b : a))
            accepted += encodeByte(c);
        if (i == 0)
        {
            check(14, 3456);
            while (seenNewPair.load() != 2)
                std::this_thread::yield();
        }
    }
    assert(accepted == frames);
    done = true;
    first.join();
    second.join();
    check(8, 90);
    assert(reads[0] > 0 && reads[1] > 0 && seenNewPair.load() == 2);
    std::printf("concurrent: %u accepted GGA, reader samples %u + %u\n",
                frames, reads[0], reads[1]);
}

} // namespace

int main()
{
    // TinyGPS++ initializes both committed quality values to zero.
    assert(std::strcmp(TinyGPSPlus::libraryVersion(), "1.1.0") == 0);
    check(0, 0);
    assert(!gps.satellites.isValid() && !gps.hdop.isValid());
    const auto rmc = sentence("GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W");
    checkPublication(rmc, true, false, {0, 0});
    checkPublication(gga("GP", 8, "0.90"), true, true, {8, 90});
    assert(gps.satellites.isValid() && gps.hdop.isValid());
    checkPublication(rmc, true, false, {8, 90});
    checkPublication(sentence("GPGGA,123520,4807.038,N,01131.000,E,1,10,1.3,545.4,M,46.9,M,,", false),
                     false, false, {8, 90});

    // All talkers recognized by TinyGPS++ 1.1.0, including GN and GL.
    for (const char *talker : {"GN", "GA", "GB", "GL"})
        checkPublication(gga(talker, 12, "1.239"), true, true, {12, 123});
    // A valid custom sentence outside the recognized GGA talker set.
    checkPublication(gga("BD", 17, "2.34"), true, false, {12, 123});
    assert(custom.isUpdated());
    assert(std::strcmp(custom.value(), "17") == 0);
    checkPublication(gga("GP", 2, "-0.127"), true, true, {2, -12});
    checkPublication(sentence("GPGGA,123521,,,,,0,00,99.99,,,,,,"),
                     true, true, {0, 9999});
    checkPublication(rmc, true, false, {0, 9999});
    checkConcurrentSnapshots();
    std::puts("GNSS quality checks passed");
}
