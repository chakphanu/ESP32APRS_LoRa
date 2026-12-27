#include "gnss/quality.h"
#include "quality_internal.h"
#include "position/gnss.h"

#include <TinyGPS++.h>
#include <freertos/semphr.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

using fw::data::ReadStatus;
using fw::gnss::FixQuality;
using fw::gnss::captureFixQuality;
using fw::gnss::capturePosition;
using fw::gnss::copyLatest;
using fw::gnss::fixQuality;
using fw::gnss::initializePositions;
using fw::gnss::refreshPositionAge;
using fw::gnss::updatePosition;
using fw::position::PositionData;
using fw::position::PositionSnapshot;
using fw::position::Source;

static_assert(sizeof(FixQuality) == 8, "Expected two 32-bit fields");

static unsigned long nowMs = 0;

unsigned long millis()
{
    assert(!mock::ownsLock);
    return nowMs;
}

namespace {

TinyGPSPlus gps;
TinyGPSCustom custom(gps, "BDGGA", 7);

unsigned legacyFlags()
{
    return (gps.location.isUpdated() ? 1u : 0u)
         | (gps.altitude.isUpdated() ? 2u : 0u)
         | (gps.speed.isUpdated() ? 4u : 0u)
         | (gps.course.isUpdated() ? 8u : 0u)
         | (gps.date.isUpdated() ? 16u : 0u)
         | (gps.time.isUpdated() ? 32u : 0u);
}

bool encodeByte(char c)
{
    ++nowMs;
    if (!gps.encode(c))
        return false;
    const unsigned flags = legacyFlags();
    updatePosition(gps);
    assert(legacyFlags() == flags);
    assert(!gps.satellites.isUpdated() && !gps.hdop.isUpdated());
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

void checkQuality(uint32_t satellites, int32_t hdopHundredths)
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

bool sameValue(const PositionData &a, const PositionData &b, bool compareSeq = true)
{
    return a.latitude == b.latitude && a.longitude == b.longitude
        && a.altitudeCm == b.altitudeCm && a.speedCentiKnots == b.speedCentiKnots
        && a.courseDeg == b.courseDeg && matches(a.quality, b.quality.satellites, b.quality.hdopHundredths)
        && a.date == b.date && a.time == b.time && a.source == b.source
        && a.valid == b.valid && a.timeValid == b.timeValid
        && a.altitudeValid == b.altitudeValid && a.dateValid == b.dateValid
        && a.qualityValid == b.qualityValid && a.motionValid == b.motionValid
        && a.locationUpdated == b.locationUpdated && (!compareSeq || a.locationSeq == b.locationSeq);
}

PositionSnapshot latest()
{
    PositionSnapshot result{};
    assert(copyLatest(result) == ReadStatus::Ok);
    return result;
}

// Inspect the publication before and after every byte, including the
// checksum digits, CR that commits the sentence and trailing LF.
PositionSnapshot checkPublication(const std::string &frame, bool valid, FixQuality expected)
{
    PositionSnapshot before{};
    const auto status = copyLatest(before);
    assert(status == ReadStatus::Ok || status == ReadStatus::Empty);
    unsigned accepted = 0;
    uint32_t publishedMs = before.publishedMs;
    PositionSnapshot current{};
    for (char c : frame)
    {
        const unsigned count = mock::attempts.load();
        const bool complete = encodeByte(c);
        const unsigned delta = mock::attempts.load() - count;
        assert(delta == unsigned(complete));
        if (complete)
        {
            assert(c == '\r');
            ++accepted;
            publishedMs = nowMs;
        }
        const auto read = copyLatest(current);
        if (status == ReadStatus::Empty && !accepted)
        {
            assert(read == ReadStatus::Empty);
            continue;
        }
        assert(read == ReadStatus::Ok && current.revision == before.revision + accepted);
        assert(current.publishedMs == publishedMs && current.value.source == Source::Gnss);
        if (!accepted)
            assert(sameValue(current.value, before.value));
        const auto quality = accepted ? expected : before.value.quality;
        assert(matches(current.value.quality, quality.satellites, quality.hdopHundredths));
        // The raw reading remains available for diagnostics even when a
        // time jump before this frame has expired the preceding GGA.
        const auto reading = current.value.qualityValid ? quality : FixQuality{};
        checkQuality(reading.satellites, reading.hdopHundredths);
    }
    assert(accepted == unsigned(valid));
    checkQuality(expected.satellites, expected.hdopHundredths);
    return current;
}

unsigned send(const std::string &frame)
{
    unsigned accepted = 0;
    for (char c : frame)
        accepted += encodeByte(c);
    return accepted;
}

void checkFailedInitialization()
{
    mock::failMutex = true;
    assert(!initializePositions());
    assert(send(gga("GP", 8, "0.90")) == 1);
    PositionSnapshot output{};
    output.revision = 123;
    assert(copyLatest(output) == ReadStatus::Empty && output.revision == 123);
    checkQuality(0, 0);
    mock::failMutex = false;
    assert(initializePositions());
    assert(copyLatest(output) == ReadStatus::Empty && output.revision == 123);
    checkPublication(sentence("GPGSV,1,1,00"), true, {8, 90});
    assert(latest().revision == 1);
    std::puts("Initialization failure and retry passed");
}

void checkBusyAndRetry()
{
    const auto baseline = checkPublication(gga("GP", 8, "0.90"), true, {8, 90});
    std::atomic<bool> held{false};
    std::atomic<bool> release{false};
    std::thread holder([&] {
        assert(xSemaphoreTake(mock::positionMutex, portMAX_DELAY) == pdTRUE);
        held = true;
        while (!release.load())
            std::this_thread::yield();
        assert(xSemaphoreGive(mock::positionMutex) == pdTRUE);
    });
    while (!held.load())
        std::this_thread::yield();

    PositionSnapshot output = baseline;
    output.revision = 123;
    assert(copyLatest(output) == ReadStatus::Busy && output.revision == 123);
    assert(sameValue(output.value, baseline.value));
    // The bounded consumer read gives up after its wait and leaves the
    // caller's output untouched instead of returning stale or partial data.
    static_assert(fw::gnss::kPositionReadWaitTicks >= 2 && fw::gnss::kPositionReadWaitTicks <= 5);
    unsigned attempts = mock::attempts.load();
    assert(capturePosition(output) == ReadStatus::Busy && output.revision == 123);
    assert(sameValue(output.value, baseline.value));
    assert(mock::attempts.load() == attempts + 1);
    FixQuality quality{77, 7777};
    assert(captureFixQuality(quality) == ReadStatus::Busy && matches(quality, 77, 7777));
    // The projection no longer waits for the held mutex. Busy reads as
    // "no satellites, HDOP unknown", never as the previous publication.
    assert(matches(fixQuality(), 0, 0));
    const uint32_t seqBefore = baseline.value.locationSeq;
    assert(send(gga("GN", 14, "2.34")) == 1);
    attempts = mock::attempts.load();
    release = true;
    holder.join();
    assert(latest().revision == baseline.revision);
    assert(sameValue(latest().value, baseline.value));
    assert(!gps.satellites.isUpdated() && !gps.hdop.isUpdated());
    const auto recovered = checkPublication(sentence("GPGSV,1,1,00"), true, {14, 234});
    assert(recovered.revision == baseline.revision + 1);
    // The commit whose publish timed out is still counted once.
    assert(recovered.value.locationSeq == seqBefore + 1);
    assert(capturePosition(output) == ReadStatus::Ok && output.revision == recovered.revision);
    assert(captureFixQuality(quality) == ReadStatus::Ok && matches(quality, 14, 234));
    std::puts("Busy read, timed-out publish and retry passed");
}

// Feed one frame to a parser without advancing the clock per byte.
unsigned feed(TinyGPSPlus &parser, const std::string &frame)
{
    unsigned accepted = 0;
    for (char c : frame)
        if (parser.encode(c))
        {
            ++accepted;
            updatePosition(parser);
        }
    return accepted;
}

void checkConcurrentSnapshots()
{
    const auto a = gga("GP", 8, "0.90");
    const auto b = sentence("GNGGA,123520,1350.000,S,10030.000,W,1,14,34.56,123.4,M,46.9,M,,");
    // Both frames are GGA. Let the last RMC's speed and course age out first,
    // so every publication below carries the same motionValid bit.
    nowMs += fw::gnss::kFixMaxAgeMs + 1;
    const auto first = checkPublication(a, true, {8, 90});
    const auto second = checkPublication(b, true, {14, 3456});
    const auto third = checkPublication(a, true, {8, 90});
    // Without a parser reset the sequence moves in step with the parser's
    // fix counter, so their difference is fixed for this parser.
    const uint32_t offset = third.value.locationSeq - gps.sentencesWithFix();

    std::atomic<unsigned> ready{0};
    std::atomic<unsigned> seenNewPair{0};
    std::atomic<bool> done{false};
    unsigned reads[2]{};
    unsigned busy[2]{};
    auto read = [&](unsigned index) {
        bool observedNewPair = false;
        uint32_t lastRevision = 0;
        uint32_t lastSeq = 0;
        do
        {
            PositionSnapshot value{};
            const auto status = index == 0 ? copyLatest(value) : capturePosition(value);
            if (status == ReadStatus::Busy)
            {
                ++busy[index];
                continue;
            }
            assert(status == ReadStatus::Ok);
            assert(sameValue(value.value, first.value, false) || sameValue(value.value, second.value, false));
            assert(value.revision >= lastRevision);
            assert(value.value.locationSeq >= lastSeq);
            lastRevision = value.revision;
            lastSeq = value.value.locationSeq;
            if (!observedNewPair && matches(value.value.quality, 14, 3456))
            {
                observedNewPair = true;
                ++seenNewPair;
            }
            ++reads[index];
            if (reads[index] == 1)
                ++ready;
        } while (!done.load());
    };

    std::thread reader1(read, 0);
    std::thread reader2(read, 1);
    while (ready.load() != 2)
        std::this_thread::yield();

    // Readers now sample millis() after copying. Keep simulated time fixed
    // while the threads run so scheduling cannot artificially expire a fix.
    // Wait for both readers to see the first new publication. A timeout can
    // delay a generation, so resend a complete frame until it is visible.
    while (seenNewPair.load() != 2)
    {
        assert(feed(gps, b) == 1);
        std::this_thread::yield();
    }

    constexpr unsigned frames = 20000;
    PositionSnapshot before{};
    auto status = copyLatest(before);
    while (status == ReadStatus::Busy)
    {
        std::this_thread::yield();
        status = copyLatest(before);
    }
    assert(status == ReadStatus::Ok);
    for (unsigned i = 0; i < frames; ++i)
        assert(feed(gps, i % 2 == 0 ? b : a) == 1);
    done = true;
    reader1.join();
    reader2.join();
    const auto after = latest().revision;
    assert(after > before.revision && after - before.revision <= frames);

    // Every frame is a fix commit. The sequence counts all of them, including
    // frames whose publication timed out under reader contention.
    const auto last = checkPublication(a, true, {8, 90});
    assert(last.value.locationSeq - gps.sentencesWithFix() == offset);
    assert(last.value.locationSeq - before.value.locationSeq >= frames + 1);
    std::printf("concurrent: %u accepted, %u published, reads %u + %u, busy %u + %u\n",
                frames, after - before.revision, reads[0], reads[1], busy[0], busy[1]);
}

void checkNativeUnits()
{
    const auto rmc = checkPublication(
        sentence("GPRMC,123525.91,A,1350.000,S,10030.000,W,25.00,123.45,211226,,,A"),
        true, {2, -12});
    assert(rmc.value.speedCentiKnots == 2500);
    assert(rmc.value.speedKnots() == 25.0 && static_cast<uint16_t>(rmc.value.speedKnots()) == 25);
    assert(rmc.value.speedKmh() == gps.speed.kmph());
    assert(rmc.value.speedKnots() == gps.speed.knots());
    assert(rmc.value.locationUpdated && rmc.value.hour() == 12 && rmc.value.minute() == 35);
    assert(rmc.value.second() == 25 && rmc.value.time == 12352591);

    const auto below = checkPublication(
        sentence("GPGGA,123526,1350.000,S,10030.000,W,1,08,0.90,304.79,M,46.9,M,,"),
        true, {8, 90});
    assert(below.value.altitudeCm == 30479);
    assert(below.value.altitudeM() == gps.altitude.meters());
    assert(below.value.altitudeFeet() == gps.altitude.feet());
    assert(static_cast<int32_t>(below.value.altitudeFeet()) == 999);
    const auto exact = checkPublication(
        sentence("GPGGA,123527,1350.000,S,10030.000,W,1,08,0.90,304.80,M,46.9,M,,"),
        true, {8, 90});
    assert(exact.value.altitudeCm == 30480);
    assert(exact.value.altitudeM() == gps.altitude.meters());
    assert(exact.value.altitudeFeet() == gps.altitude.feet());
    assert(static_cast<int32_t>(exact.value.altitudeFeet()) == 1000);
    const auto negative = checkPublication(
        sentence("GPGGA,123528,1350.000,S,10030.000,W,1,08,0.90,-30.48,M,46.9,M,,"),
        true, {8, 90});
    assert(negative.value.altitudeCm == -3048);
    assert(negative.value.altitudeM() == gps.altitude.meters());
    assert(negative.value.altitudeFeet() == gps.altitude.feet());
    assert(static_cast<int32_t>(negative.value.altitudeFeet()) == -100);
}

void checkFixed()
{
    const auto fixed = fw::position::fixed(13.0, 100.0, 20.0);
    assert(fixed.source == Source::Fixed && fixed.valid && fixed.altitudeValid);
    assert(fixed.latitude == 13.0 && fixed.longitude == 100.0 && fixed.altitudeM() == 20.0);
    assert(fixed.speedKmh() == 0 && fixed.courseDeg == 0 && matches(fixed.quality, 0, 0));
    assert(!fixed.timeValid && !fixed.dateValid && fixed.date == 0 && fixed.time == 0);
    assert(!fixed.locationUpdated && fixed.altitudeCm == 2000 && fixed.speedCentiKnots == 0);
    // A fixed position carries no receiver SAT, HDOP, speed or course.
    assert(!fixed.qualityValid && !fixed.motionValid);
    assert(latest().value.source == Source::Gnss);
}

// A replaced parser restarts its own fix counter. The published sequence must
// still change exactly once per commit and never repeat an older value.
void checkParserReset()
{
    const auto before = latest().value.locationSeq;
    TinyGPSPlus fresh;
    const auto frame = gga("GP", 9, "1.00");
    unsigned accepted = 0;
    for (char c : frame)
        if (fresh.encode(c))
        {
            ++accepted;
            updatePosition(fresh);
        }
    assert(accepted == 1 && fresh.sentencesWithFix() == 1);
    assert(latest().value.locationSeq == before + 1);
    for (char c : sentence("GPGSV,1,1,00"))
        if (fresh.encode(c))
            updatePosition(fresh);
    assert(latest().value.locationSeq == before + 1);
    std::puts("Location sequence across a parser reset passed");
}

// An RMC-only receiver never sends GGA: speed and course are readings, the
// zero satellites and HDOP are placeholders.
void checkRmcOnlyReceiver()
{
    TinyGPSPlus fresh;
    for (char c : sentence("GPRMC,123530,A,1350.000,S,10030.000,W,0.00,0.00,211226,,,A"))
        if (fresh.encode(c))
            updatePosition(fresh);
    const auto value = latest().value;
    assert(value.valid && value.motionValid && value.speedCentiKnots == 0 && value.courseDeg == 0);
    assert(!value.qualityValid && matches(value.quality, 0, 0));
    // Placeholder SAT/HDOP is no reading: Empty, output untouched.
    FixQuality quality{77, 7777};
    assert(captureFixQuality(quality) == ReadStatus::Empty && matches(quality, 77, 7777));
    assert(matches(fixQuality(), 0, 0));
    std::puts("RMC-only receiver validity passed");
}

void checkReadDeadlines()
{
    TinyGPSPlus rx;
    constexpr uint32_t start = UINT32_MAX - 5000;
    constexpr uint32_t limit = fw::gnss::kFixMaxAgeMs;
    nowMs = start;
    assert(feed(rx, gga("GP", 9, "0.80")) == 1);
    nowMs = start + 2000;
    assert(feed(rx, sentence("GPRMC,123600,A,1350.000,S,10030.000,W,10.00,90.00,221226,,,A")) == 1);
    nowMs = start + 9000;
    assert(feed(rx, sentence("GPGSV,1,1,00")) == 1);
    const auto last = latest();

    // No refresh, no new publication. The last GSV renews no groups.
    nowMs = start + limit;
    assert(latest().value.altitudeValid && latest().value.qualityValid);
    checkQuality(9, 80);
    nowMs = start + limit + 1;
    PositionSnapshot snapshot{};
    assert(capturePosition(snapshot) == ReadStatus::Ok);
    assert(!snapshot.value.altitudeValid && !snapshot.value.qualityValid);
    assert(snapshot.value.valid && snapshot.value.motionValid);
    FixQuality untouched{77, 7777};
    assert(captureFixQuality(untouched) == ReadStatus::Empty && matches(untouched, 77, 7777));
    nowMs = start + 2000 + limit;
    assert(latest().value.valid && latest().value.motionValid);
    nowMs = start + 2000 + limit + 1;
    snapshot = latest();
    assert(!snapshot.value.valid && !snapshot.value.motionValid);
    assert(snapshot.revision == last.revision && snapshot.publishedMs == last.publishedMs);
    assert(snapshot.value.dateValid && snapshot.value.timeValid);
}

void checkFullWrap()
{
    TinyGPSPlus rx;
    const auto ggaFix = gga("GP", 9, "0.80");
    const auto rmcFix = sentence("GPRMC,123600,A,1350.000,S,10030.000,W,10.00,90.00,221226,,,A");
    const auto noFix = sentence("GPGGA,123601,,,,,0,03,9.99,,,,,,");
    constexpr uint32_t start = UINT32_MAX - 5000;
    constexpr uint32_t limit = fw::gnss::kFixMaxAgeMs;
    nowMs = start;
    assert(feed(rx, ggaFix) == 1 && feed(rx, rmcFix) == 1);
    const auto seq = latest().value.locationSeq;
    nowMs = start + limit; // A short interval across zero is still current.
    refreshPositionAge(rx);
    auto value = latest().value;
    assert(value.valid && value.qualityValid && value.motionValid && value.altitudeValid);

    const auto wrap = [&] {
        nowMs = start + limit + 1;
        refreshPositionAge(rx);
        const auto expired = latest();
        assert(!expired.value.valid && !expired.value.qualityValid);
        assert(!expired.value.altitudeValid && !expired.value.motionValid);
        nowMs = start; // The same millisecond one full counter period later.
        assert(rx.location.age() == 0);
        refreshPositionAge(rx);
        assert(latest().revision == expired.revision);
        assert(feed(rx, sentence("GPGSV,1,1,00")) == 1);
        assert(sameValue(latest().value, expired.value));
    };

    wrap();
    // These are the same readings at the same 32-bit timestamp as before.
    assert(feed(rx, rmcFix) == 1);
    value = latest().value;
    assert(value.valid && value.motionValid && !value.qualityValid && !value.altitudeValid);
    assert(value.locationSeq == seq + 1);
    wrap();
    assert(feed(rx, noFix) == 1);
    value = latest().value;
    assert(!value.valid && !value.motionValid && value.qualityValid && !value.altitudeValid);
    assert(value.locationSeq == seq + 1);
    assert(feed(rx, ggaFix) == 1);
    value = latest().value;
    assert(value.valid && !value.motionValid && value.qualityValid && value.altitudeValid);
    assert(value.locationSeq == seq + 2);
    assert(rx.location.isUpdated() && rx.altitude.isUpdated() && rx.speed.isUpdated() &&
           rx.course.isUpdated() && rx.date.isUpdated() && rx.time.isUpdated());
}

void checkFixAge()
{
    constexpr uint32_t maxAge = fw::gnss::kFixMaxAgeMs;
    static_assert(maxAge == 10000);
    TinyGPSPlus rx;
    const auto fixGga = sentence("GPGGA,123600,1350.000,S,10030.000,W,1,09,0.80,12.5,M,46.9,M,,");
    const auto fixRmc = sentence("GPRMC,123600,A,1350.000,S,10030.000,W,10.00,90.00,221226,,,A");
    const auto lostGga = sentence("GPGGA,123601,,,,,0,03,9.99,,,,,,");
    const auto lostRmc = sentence("GPRMC,123601,V,,,,,,,221226,,,N");
    fw::position::LocationCursor cursor;

    // 1. Fix with everything current.
    assert(feed(rx, fixGga) == 1 && feed(rx, fixRmc) == 1);
    auto value = latest().value;
    assert(value.valid && value.altitudeValid && value.qualityValid && value.motionValid);
    assert(cursor.advance(ReadStatus::Ok, value));
    const uint32_t fixSeq = value.locationSeq;
    const unsigned long committed = nowMs;

    // 2. Signal lost while the receiver keeps talking: no-fix GGA and RMC V
    // every second. The fix stays current up to the limit, then ages out.
    for (uint32_t elapsed = 1000; elapsed <= maxAge + 2000; elapsed += 1000)
    {
        nowMs = committed + elapsed;
        assert(feed(rx, lostGga) == 1 && feed(rx, lostRmc) == 1);
        value = latest().value;
        const bool current = elapsed <= maxAge;
        assert(value.valid == current && value.altitudeValid == current);
        assert(value.motionValid == current);
        // A no-fix GGA still reports satellites and HDOP.
        assert(value.qualityValid && value.quality.satellites == 3);
        assert(value.timeValid && value.dateValid && value.locationSeq == fixSeq);
        assert(!cursor.advance(ReadStatus::Ok, value));
        // The last fix stays in the value fields for diagnostics only.
        assert(value.latitude < -13.83 && value.latitude > -13.84);
    }

    // 3. Re-acquire: one new commit makes the fix current again and the
    // BUOY cursor fires once for it.
    nowMs += 1000;
    assert(feed(rx, fixGga) == 1 && feed(rx, fixRmc) == 1);
    value = latest().value;
    assert(value.valid && value.altitudeValid && value.qualityValid && value.motionValid);
    assert(value.locationSeq == fixSeq + 2);
    assert(cursor.advance(ReadStatus::Ok, value) && !cursor.advance(ReadStatus::Ok, value));

    // 4. The receiver goes silent. The task-loop refresh must still publish
    // the expiry even though readers independently check commit ages.
    const auto silentFrom = latest();
    const unsigned long lastCommit = nowMs;
    nowMs = lastCommit + maxAge;
    refreshPositionAge(rx);
    assert(latest().revision == silentFrom.revision);
    nowMs = lastCommit + maxAge + 1;
    refreshPositionAge(rx);
    const auto silent = latest();
    assert(silent.revision == silentFrom.revision + 1 && silent.publishedMs == nowMs);
    assert(!silent.value.valid && !silent.value.altitudeValid);
    assert(!silent.value.qualityValid && !silent.value.motionValid);
    // The kept SAT/HDOP (9, 0.80) is not reported once aged out.
    assert(matches(silent.value.quality, 9, 80));
    FixQuality aged{77, 7777};
    assert(captureFixQuality(aged) == ReadStatus::Empty && matches(aged, 77, 7777));
    assert(matches(fixQuality(), 0, 0));
    assert(silent.value.timeValid && silent.value.locationSeq == silentFrom.value.locationSeq);
    assert(!cursor.advance(ReadStatus::Ok, silent.value));
    // Repeated passes publish nothing new.
    for (int pass = 0; pass < 100; ++pass)
    {
        nowMs += 10;
        refreshPositionAge(rx);
    }
    assert(latest().revision == silent.revision);

    // 5. A re-acquire whose publish times out is retried by the refresh.
    std::atomic<bool> held{false};
    std::atomic<bool> release{false};
    std::thread holder([&] {
        assert(xSemaphoreTake(mock::positionMutex, portMAX_DELAY) == pdTRUE);
        held = true;
        while (!release.load())
            std::this_thread::yield();
        assert(xSemaphoreGive(mock::positionMutex) == pdTRUE);
    });
    while (!held.load())
        std::this_thread::yield();
    nowMs += 1000;
    assert(feed(rx, fixGga) == 1);
    release = true;
    holder.join();
    assert(latest().revision == silent.revision && !latest().value.valid);
    refreshPositionAge(rx);
    value = latest().value;
    assert(latest().revision == silent.revision + 1 && value.valid && value.qualityValid);
    // The RMC speed and course are older than the limit: still not current.
    assert(!value.motionValid);
    assert(cursor.advance(ReadStatus::Ok, value));
    std::puts("Fix age: lost signal, silent receiver, re-acquire and retry passed");
}

} // namespace

int main(int argc, char **argv)
{
    assert(std::strcmp(TinyGPSPlus::libraryVersion(), "1.1.0") == 0);
    if (argc == 2 && std::strcmp(argv[1], "no_mutex") == 0)
    {
        checkFailedInitialization();
        return 0;
    }
    assert(argc == 1);
    PositionSnapshot boot{};
    boot.revision = 123;
    assert(copyLatest(boot) == ReadStatus::Empty && boot.revision == 123);
    checkQuality(0, 0);
    assert(initializePositions());
    assert(initializePositions());
    assert(copyLatest(boot) == ReadStatus::Empty && boot.revision == 123);

    auto first = checkPublication(sentence("GPGGA,123518,,,,,0,00,99.99,,,,,,"), true, {0, 9999});
    assert(!first.value.valid && !first.value.altitudeValid && first.value.timeValid && !first.value.dateValid);
    assert(first.value.date == 0 && first.value.time == 12351800 && !first.value.locationUpdated);
    assert(first.value.locationSeq == 0);
    // A no-fix GGA reports satellites and HDOP, but no speed or course.
    assert(first.value.qualityValid && !first.value.motionValid);
    assert(first.value.year() == 2000 && first.value.month() == 0 && first.value.day() == 0);

    const auto ggaPosition = checkPublication(gga("GP", 8, "0.90"), true, {8, 90});
    assert(ggaPosition.value.valid && ggaPosition.value.altitudeValid && ggaPosition.value.timeValid);
    assert(ggaPosition.value.locationUpdated && ggaPosition.value.altitudeCm == 54540);
    assert(ggaPosition.value.locationSeq == 1);
    // GGA never carries speed or course: their zeros are placeholders.
    assert(ggaPosition.value.qualityValid && !ggaPosition.value.motionValid);
    assert(ggaPosition.value.latitude == 48.1173 && ggaPosition.value.altitudeM() == 545.4);
    assert(!ggaPosition.value.dateValid && ggaPosition.value.speedKmh() == 0 && ggaPosition.value.courseDeg == 0);
    assert(legacyFlags() == (1u | 2u | 32u));

    const auto rmc = sentence("GNRMC,123520.45,A,1350.000,S,10030.000,W,12.34,123.45,211226,,,A");
    const auto rmcPosition = checkPublication(rmc, true, {8, 90});
    assert(rmcPosition.value.latitude < 0 && rmcPosition.value.longitude == -100.5);
    assert(rmcPosition.value.speedKmh() == _GPS_KMPH_PER_KNOT * 1234 / 100.0);
    assert(rmcPosition.value.speedCentiKnots == 1234 && rmcPosition.value.speedKnots() == 12.34);
    assert(rmcPosition.value.courseDeg == 123.45 && rmcPosition.value.altitudeM() == 545.4);
    assert(rmcPosition.value.dateValid && rmcPosition.value.date == 211226 && rmcPosition.value.time == 12352045);
    assert(legacyFlags() == 63u && rmcPosition.value.locationUpdated);
    assert(rmcPosition.value.locationSeq == 2);
    assert(rmcPosition.value.qualityValid && rmcPosition.value.motionValid);
    assert(rmcPosition.value.year() == 2026 && rmcPosition.value.month() == 12 && rmcPosition.value.day() == 21);
    assert(rmcPosition.value.hour() == 12 && rmcPosition.value.minute() == 35 && rmcPosition.value.second() == 20);

    checkPublication(sentence("GPGGA,123520,4807.038,N,01131.000,E,1,10,1.3,545.4,M,46.9,M,,", false),
                     false, {8, 90});
    const auto noFix = checkPublication(sentence("GPGGA,123521,,,,,0,00,99.99,,,,,,"), true, {0, 9999});
    assert(noFix.value.valid && noFix.value.altitudeValid && noFix.value.locationUpdated);
    // The sticky flag still reads true here; the sequence does not move
    // because neither the bad checksum nor the no-fix GGA committed a location.
    assert(noFix.value.locationSeq == 2);
    assert(noFix.value.latitude == rmcPosition.value.latitude && noFix.value.speedKmh() == rmcPosition.value.speedKmh());
    assert(noFix.value.time == 12352100);
    const auto invalidRmc = checkPublication(sentence("GPRMC,123522,V,,,,,,,211226,,,N"), true, {0, 9999});
    assert(invalidRmc.value.valid && invalidRmc.value.latitude == noFix.value.latitude);
    assert(invalidRmc.value.time == 12352200 && invalidRmc.value.date == 211226);
    assert(invalidRmc.value.locationSeq == 2);

    // Legacy consumers still control their own mutable update flags.
    (void)gps.location.lat();
    (void)gps.time.hour();
    const unsigned flags = legacyFlags();
    const auto unchanged = checkPublication(sentence("GPGSV,1,1,00"), true, {0, 9999});
    auto expected = invalidRmc.value;
    expected.locationUpdated = false;
    assert(sameValue(unchanged.value, expected) && legacyFlags() == flags);

    assert(unchanged.value.locationSeq == 2);

    uint32_t seq = 2;
    for (const char *talker : {"GN", "GA", "GB", "GL"})
        assert(checkPublication(gga(talker, 12, "1.239"), true, {12, 123}).value.locationSeq == ++seq);
    // BDGGA is not parsed as GGA by TinyGPS++, so it commits no location.
    assert(checkPublication(gga("BD", 17, "2.34"), true, {12, 123}).value.locationSeq == seq);
    assert(custom.isUpdated() && std::strcmp(custom.value(), "17") == 0);
    assert(checkPublication(gga("GP", 2, "-0.127"), true, {2, -12}).value.locationSeq == ++seq);
    checkNativeUnits();
    assert(latest().value.locationSeq == seq + 4);
    checkFixed();
    checkBusyAndRetry();
    checkConcurrentSnapshots();
    checkParserReset();
    checkRmcOnlyReceiver();
    checkFixAge();
    checkReadDeadlines();
    checkFullWrap();
    std::puts("GNSS position and quality checks passed");
}
