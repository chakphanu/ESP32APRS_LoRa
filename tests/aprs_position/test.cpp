#define OLED
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "main.h"
#include "millis_timer.h"
#include "aprs/beacon.h"
#include "aprs/intervals.h"
#include "aprs/position.h"
#include "aprs/reports.h"
#include "aprs/station.h"
#include "aprs/telemetry.h"
#include "aprs/telemetry_internal.h"
#include "aprs/tx.h"
#include "app/power_activity.h"
#include "display/present.h"
#include "display/queue.h"
#include "parse_aprs.h"
#include "position/gnss.h"

#include "aprs/position_read.h"
#include "aprs/position_text.h"

Configuration config;
double LastLat, LastLng;
time_t lastTimeStamp;
uint16_t TLM_SEQ, IGATE_TLM_SEQ, DIGI_TLM_SEQ;
int trkTlmInvCount, igateTlmInvCount, digiTlmInvCount;
std::atomic<uint8_t> Sleep_Activate;
static MillisTimer tickTimer, trackerStatusTimer, igateTimer, digiTimer;
static uint32_t nowMs;
static time_t nowSec;
static char sts[80];
static unsigned copies, activities;
static fw::data::ReadStatus positionStatus;
static fw::position::PositionSnapshot publication;
static bool mutateAfterCopy;
static std::vector<String> packets;
static std::string popupName, popupText;
static std::vector<fw::position::PositionData> logs;

extern "C" time_t __wrap_time(time_t *value)
{
    if (value)
        *value = nowSec;
    return nowSec;
}

uint32_t millis() { return nowMs; }


// The bounded consumer read. Busy and Empty leave `out` untouched.
fw::data::ReadStatus fw::gnss::capturePosition(fw::position::PositionSnapshot &out)
{
    ++copies;
    if (positionStatus != fw::data::ReadStatus::Ok)
        return positionStatus;
    out = publication;
    if (mutateAfterCopy)
    {
        mutateAfterCopy = false;
        publication.value.latitude = -1.5;
        publication.value.longitude = -2.5;
        publication.value.altitudeCm = 99900;
        publication.value.speedCentiKnots = 100;
        publication.value.courseDeg = 220;
        publication.value.quality = {0, 9999};
        publication.value.valid = false;
        ++publication.revision;
    }
    return fw::data::ReadStatus::Ok;
}

void fw::power::noteStandbyActivity(unsigned long ms)
{
    assert(ms == 5000);
    ++activities;
}

bool pkgTxPush(const char *info, size_t len, int delay, uint8_t mode, const DigiKey *)
{
    assert(delay == 0 && mode == RF_CHANNEL);
    packets.emplace_back(info, len);
    return true;
}

void logTracker(const fw::position::PositionData &fix) { logs.push_back(fix); }
void logIGate(const fw::position::PositionData &fix) { logs.push_back(fix); }
void logDigi(const fw::position::PositionData &fix) { logs.push_back(fix); }

void pushTxDisp(uint8_t channel, const char *name, char *info)
{
    assert(channel == TXCH_RF);
    popupName = name;
    popupText = info;
}

void tracker_status(const char *) { assert(false); }
void sendTelemetry_trk_metadata(const fw::aprs::PositionTelemetryChannels &) { assert(false); }
void sendTelemetry_igate_metadata(const fw::aprs::PositionTelemetryChannels &) { assert(false); }
void sendTelemetry_digi_metadata(const fw::aprs::PositionTelemetryChannels &) { assert(false); }
bool fw::aprs::capturePositionTelemetryPlan(PositionTelemetryPlan &, const uint8_t (&)[5],
                                          const uint8_t (&)[5], const float (&)[5], const float (&)[5])
{
    assert(false);
    return false;
}
void fw::aprs::appendPositionTelemetry(LineWriter &, uint16_t, const PositionTelemetryPlan &) { assert(false); }

#include "queue.inc"

static void trackerTick()
{
#include "tracker.inc"
}

static void igateTick()
{
#include "igate.inc"
}

static void digiTick()
{
#include "digi.inc"
}

static void publishFix(const fw::position::PositionData &fix)
{
    publication.value = fix;
    ++publication.revision;
}

static void reset()
{
    config = {};
    config.trk_en = config.trk_gps = config.trk_loc2rf = true;
    config.igate_bcn = config.igate_gps = config.igate_loc2rf = true;
    config.digi_bcn = config.digi_gps = config.digi_loc2rf = true;
    config.trk_interval = 60;
    config.trk_slowinterval = 120;
    config.trk_maxinterval = 90;
    config.trk_mininterval = 10;
    config.trk_lspeed = 5;
    config.trk_hspeed = 100;
    config.trk_minangle = 25;
    config.igate_interval = 30;
    config.digi_interval = 40;
    config.trk_mice_type = 8;
    config.trk_altitude = true;
    config.log = LOG_TRACKER | LOG_IGATE | LOG_DIGI;
    strcpy(config.trk_mycall, "N0TRK");
    strcpy(config.igate_mycall, "N0IG");
    strcpy(config.digi_mycall, "N0DIG");
    strcpy(config.trk_comment, "Track");
    strcpy(config.igate_comment, "Igate");
    strcpy(config.digi_comment, "Digi");
    strcpy(config.trk_symbol, "/>");
    strcpy(config.trk_symstop, "/-");
    strcpy(config.trk_symmove, "/>");
    strcpy(config.igate_symbol, "/&");
    strcpy(config.digi_symbol, "/#");
    config.trk_lat = config.igate_lat = config.digi_lat = -13.25;
    config.trk_lon = config.igate_lon = config.digi_lon = 100.50;
    config.trk_alt = config.igate_alt = config.digi_alt = 42.5;
    LastLat = LastLng = 0;
    lastTimeStamp = 0;
    tx_counter = 0;
    tx_interval = config.trk_interval;
    EVENT_TX_POSITION = 0;
    SB_SPEED = SB_SPEED_OLD = 0;
    SB_HEADING = last_heading = 0;
    nowMs = 1000;
    nowSec = 1700000000;
    tickTimer.restart(nowMs, 1); // Due from the next millisecond on.
    trackerStatusTimer = igateTimer = digiTimer = MillisTimer();
    trkTlmInvCount = igateTlmInvCount = digiTlmInvCount = 0;
    TLM_SEQ = IGATE_TLM_SEQ = DIGI_TLM_SEQ = 0;
    copies = activities = 0;
    packets.clear();
    logs.clear();
    Sleep_Activate = 255;
    positionStatus = fw::data::ReadStatus::Ok;
    mutateAfterCopy = false;
    publication = {};
    fw::position::PositionData fix{};
    fix.source = fw::position::Source::Gnss;
    fix.valid = fix.altitudeValid = true;
    fix.latitude = 13.123456;
    fix.longitude = 100.123456;
    fix.altitudeCm = 4234;
    fix.speedCentiKnots = 2500;
    fix.courseDeg = 91.75;
    fix.quality = {6, 90};
    // A current receiver: GGA and RMC readings, not placeholders.
    fix.qualityValid = fix.motionValid = true;
    publishFix(fix);
}

// The deadline of a schedule, as the recorded trace shows it: 0 for one that was never
// started, and the time of the reset for the tick that did not run.
static unsigned long deadline(const MillisTimer &timer)
{
    uint32_t low = 0, high = 1u << 31;
    while (low < high)
    {
        const uint32_t middle = low + (high - low) / 2;
        if (timer.due(nowMs + middle))
            high = middle;
        else
            low = middle + 1;
    }
    return low == 0 ? 0 : low == 1 ? nowMs : nowMs + low;
}

static void emit(const char *name)
{
    printf("%s:%lu:%lu:%lu:%u:%u:%u:%d:%u:%u\n", name, deadline(tickTimer),
           deadline(igateTimer), deadline(digiTimer), tx_counter, tx_interval,
           unsigned(SB_SPEED), SB_HEADING, unsigned(EVENT_TX_POSITION), activities);
    for (const auto &packet : packets)
    {
        for (unsigned char byte : packet)
            printf("%02x", byte);
        puts("");
    }
    for (const auto &record : logs)
        printf("log:%.9f,%.9f,%.6f,%.6f\n", record.latitude, record.longitude,
               record.speedKmh(), record.courseDeg);
}

static void stableReports()
{
    reset();
    EVENT_TX_POSITION = 1;
    trackerTick();
    assert(packets.size() == 1 && packets[0].find("091/025") != String::npos);
    emit("tracker-25-knots");

    reset();
    config.trk_compress = true;
    LastLat = 13.123;
    LastLng = 100.123;
    lastTimeStamp = nowSec - 20;
    EVENT_TX_POSITION = 1;
    trackerTick();
    assert(LastLat == publication.value.latitude && LastLng == publication.value.longitude);
    assert(lastTimeStamp == nowSec && packets.size() == 1);
    emit("tracker-retained-position");

    // At low speed the logger receives the original motion even after the
    // tracker has made this fix the new origin for a later estimate.
    reset();
    publication.value.speedCentiKnots = 216;
    publication.value.courseDeg = 81;
    EVENT_TX_POSITION = 1;
    trackerTick();
    assert(packets.size() == 1 && packets[0].find("081/002") != String::npos);
    assert(logs.size() == 1 && logs[0].motionValid && logs[0].speedCentiKnots == 216);
    assert(logs[0].courseDeg == 81 && LastLat == logs[0].latitude && LastLng == logs[0].longitude);
    assert(lastTimeStamp == nowSec);

    reset();
    config.trk_compress = true;
    strcpy(config.trk_item, "OBJ");
    auto fix = publication.value;
    fix.speedCentiKnots = 499;
    publishFix(fix);
    EVENT_TX_POSITION = 1;
    trackerTick();
    emit("tracker-compressed-altitude");

    reset();
    config.trk_compress = true;
    config.trk_mice_type = 1;
    EVENT_TX_POSITION = 1;
    trackerTick();
    emit("tracker-mice");

    reset();
    config.trk_gps = false;
    config.trk_compress = true;
    config.trk_mice_type = 1;
    EVENT_TX_POSITION = 1;
    trackerTick();
    emit("fixed-tracker-mice");

    reset();
    config.trk_gps = false;
    EVENT_TX_POSITION = 1;
    trackerTick();
    emit("fixed-tracker");

    reset();
    config.trk_smartbeacon = true;
    tickTimer.restart(nowMs, 0);
    tx_counter = 61;
    trackerTick();
    emit("tracker-smartbeacon-due");

    for (auto quality : {fw::gnss::FixQuality{3, 999}, fw::gnss::FixQuality{4, 1000},
                         fw::gnss::FixQuality{4, 999}})
    {
        reset();
        config.trk_smartbeacon = true;
        tickTimer.restart(nowMs, 0);
        fix = publication.value;
        fix.quality = quality;
        publishFix(fix);
        SB_SPEED = 8;
        trackerTick();
        const bool passes = quality.satellites > 3 && quality.hdop() < 10;
        assert(SB_SPEED == (passes ? 46 : 7));
        assert(SB_HEADING == (passes ? 91 : 0));
        printf("quality:%u:%d\n", quality.satellites, quality.hdopHundredths);
        emit("tracker-quality-boundary");
    }

    reset();
    config.igate_timestamp = true;
    strcpy(config.igate_object, "IGATE");
    igateTick();
    assert(deadline(igateTimer) == nowMs + 30000);
    assert(packets.size() == 1 && logs.size() == 1);
    emit("igate-timestamp");

    reset();
    config.digi_timestamp = true;
    digiTick();
    assert(deadline(digiTimer) == nowMs + 40000);
    assert(packets.size() == 1 && logs.size() == 1);
    emit("digi-timestamp");

    reset();
    config.igate_gps = config.digi_gps = false;
    igateTick();
    digiTick();
    emit("fixed-igate-digi");

    reset();
    fix = publication.value;
    fix.valid = false;
    publishFix(fix);
    igateTick();
    digiTick();
    assert(deadline(igateTimer) == 0 && deadline(digiTimer) == nowMs + 40000);
    assert(packets.empty() && logs.empty());
    emit("invalid-igate-digi");

    reset();
    config.log = 0;
    fix = publication.value;
    fix.valid = false;
    publishFix(fix);
    EVENT_TX_POSITION = 1;
    trackerTick();
    emit("invalid-tracker-status");
}

struct TrackerState {
    unsigned long tick, igate, digi;
    unsigned counter;
    uint16_t interval;
    uint16_t speed, speedOld;
    int16_t heading, lastHeading;
    char event;
    double lastLat, lastLng;
    time_t lastStamp;
    int tlmCount;
    uint16_t tlmSeq;
    uint8_t sleep;
    unsigned activityCount;

    static TrackerState now()
    {
        return {deadline(tickTimer), deadline(igateTimer), deadline(digiTimer), tx_counter, tx_interval,
                SB_SPEED, SB_SPEED_OLD, SB_HEADING, last_heading, EVENT_TX_POSITION,
                LastLat, LastLng, lastTimeStamp, trkTlmInvCount, TLM_SEQ, Sleep_Activate.load(),
                ::activities};
    }
    bool operator==(const TrackerState &o) const
    {
        return tick == o.tick && igate == o.igate && digi == o.digi && counter == o.counter &&
               interval == o.interval && speed == o.speed && speedOld == o.speedOld &&
               heading == o.heading && lastHeading == o.lastHeading && event == o.event &&
               lastLat == o.lastLat && lastLng == o.lastLng && lastStamp == o.lastStamp &&
               tlmCount == o.tlmCount && tlmSeq == o.tlmSeq && sleep == o.sleep &&
               activityCount == o.activityCount;
    }
};

// Busy defers: no packet, no log, no counter or SmartBeacon change, and the
// next pass with a publication proceeds as if the busy pass never happened.
static void busyDefers()
{
    for (bool smart : {false, true})
        for (bool gpsMode : {true, false})
        {
            reset();
            config.trk_smartbeacon = smart;
            config.trk_gps = gpsMode;
            config.trk_compress = !gpsMode;
            config.trk_mice_type = gpsMode ? 8 : 1;
            // A fixed tracker tick needs no GNSS; keep it idle so only the
            // beacon waits on the read.
            tickTimer.restart(nowMs, gpsMode ? 0 : 1);
            tx_counter = 70;
            SB_SPEED = SB_SPEED_OLD = 40;
            SB_HEADING = last_heading = 10;
            EVENT_TX_POSITION = 2;
            LastLat = 13.0;
            LastLng = 100.0;
            lastTimeStamp = nowSec - 30;
            const auto before = TrackerState::now();
            positionStatus = fw::data::ReadStatus::Busy;
            trackerTick();
            assert(copies == 1 && packets.empty() && logs.empty());
            assert(TrackerState::now() == before);
            // A second busy pass changes nothing either.
            trackerTick();
            assert(copies == 2 && packets.empty() && TrackerState::now() == before);

            positionStatus = fw::data::ReadStatus::Ok;
            trackerTick();
            assert(copies == 3 && packets.size() == 1 && logs.size() == 1);
            assert(EVENT_TX_POSITION == 0 && tx_counter == 0);
            assert(deadline(tickTimer) == (gpsMode ? nowMs + 1000 : nowMs));
            if (!gpsMode)
            {
                // Mic-E altitude 42 m from the publication (base 91 of
                // 10042), never the 0 m form "3r}.
                assert(packets[0].find("\"4A}") != String::npos);
            }
            // The same pass sequence with no busy read gives the same packet.
            const auto expected = packets;
            reset();
            config.trk_smartbeacon = smart;
            config.trk_gps = gpsMode;
            config.trk_compress = !gpsMode;
            config.trk_mice_type = gpsMode ? 8 : 1;
            // A fixed tracker tick needs no GNSS; keep it idle so only the
            // beacon waits on the read.
            tickTimer.restart(nowMs, gpsMode ? 0 : 1);
            tx_counter = 70;
            SB_SPEED = SB_SPEED_OLD = 40;
            SB_HEADING = last_heading = 10;
            EVENT_TX_POSITION = 2;
            LastLat = 13.0;
            LastLng = 100.0;
            lastTimeStamp = nowSec - 30;
            trackerTick();
            assert(packets == expected);
        }

    // A busy read on a due tick with no pending beacon: the tick waits.
    reset();
    config.trk_smartbeacon = true;
    tickTimer.restart(nowMs, 0);
    SB_SPEED = 8;
    positionStatus = fw::data::ReadStatus::Busy;
    trackerTick();
    assert(copies == 1 && SB_SPEED == 8 && tx_counter == 0 && deadline(tickTimer) == 0);
    positionStatus = fw::data::ReadStatus::Ok;
    trackerTick();
    assert(copies == 2 && SB_SPEED == 46 && tx_counter == 1 && deadline(tickTimer) == nowMs + 1000);

    // IGate: no beacon and no interval while busy, then a normal beacon.
    reset();
    positionStatus = fw::data::ReadStatus::Busy;
    igateTick();
    assert(copies == 1 && packets.empty() && logs.empty() && deadline(igateTimer) == 0);
    positionStatus = fw::data::ReadStatus::Ok;
    igateTick();
    assert(copies == 2 && packets.size() == 1 && logs.size() == 1);
    assert(deadline(igateTimer) == nowMs + 30000);

    // Digi: a busy read does not spend the interval, unlike a missing fix.
    reset();
    positionStatus = fw::data::ReadStatus::Busy;
    digiTick();
    assert(copies == 1 && packets.empty() && logs.empty() && deadline(digiTimer) == 0);
    positionStatus = fw::data::ReadStatus::Ok;
    digiTick();
    assert(copies == 2 && packets.size() == 1 && logs.size() == 1);
    assert(deadline(digiTimer) == nowMs + 40000);
}

// Empty (no publication yet) behaves like the receiver before its first fix,
// exactly as the parser-backed code did.
static void emptyMatchesNoFix()
{
    reset();
    positionStatus = fw::data::ReadStatus::Empty;
    EVENT_TX_POSITION = 1;
    trackerTick();
    // Status-only report and an unconditional log row, as before.
    assert(copies == 1 && packets.size() == 1 && packets[0].find(":>") != String::npos);
    assert(logs.size() == 1 && logs[0].latitude == 0 && logs[0].longitude == 0 &&
           logs[0].source == fw::position::Source::Gnss);
    igateTick();
    digiTick();
    assert(copies == 3 && packets.size() == 1 && logs.size() == 1);
    assert(deadline(igateTimer) == 0 && deadline(digiTimer) == nowMs + 40000);

    reset();
    positionStatus = fw::data::ReadStatus::Empty;
    config.trk_smartbeacon = true;
    tickTimer.restart(nowMs, 0);
    SB_SPEED = 8;
    trackerTick();
    // No motion reading yet: the old speed is dropped and the rate falls
    // back to the slow interval.
    assert(copies == 1 && SB_SPEED == 0 && tx_counter == 1 && packets.empty());
    assert(tx_interval == config.trk_slowinterval && EVENT_TX_POSITION == 0);

    // A fixed Mic-E report carries the altitude of the settings, 42 m, and
    // nothing of the receiver.
    reset();
    positionStatus = fw::data::ReadStatus::Empty;
    config.trk_gps = false;
    config.trk_compress = true;
    config.trk_mice_type = 1;
    EVENT_TX_POSITION = 1;
    trackerTick();
    const auto empty = packets;
    reset();
    config.trk_gps = false;
    config.trk_compress = true;
    config.trk_mice_type = 1;
    auto fix = publication.value;
    fix.altitudeCm = 0;
    fix.altitudeValid = false;
    publishFix(fix);
    EVENT_TX_POSITION = 1;
    trackerTick();
    assert(packets == empty && empty.size() == 1 && empty[0].find("\"4A}") != String::npos);
}

// Run one SmartBeacon tick with a due beacon, then IGate and Digi, from one
// publication. Returns everything that reaches the wire or the log.
struct WireResult {
    decltype(packets) sent;
    size_t logRows;
    TrackerState state;
};

template <class Mutate>
static WireResult runWire(Mutate mutate)
{
    reset();
    config.trk_smartbeacon = true;
    auto fix = publication.value;
    mutate(fix);
    publishFix(fix);
    tickTimer.restart(nowMs, 0);
    EVENT_TX_POSITION = 1;
    trackerTick();
    igateTick();
    digiTick();
    return {packets, logs.size(), TrackerState::now()};
}

static bool sameWire(const WireResult &a, const WireResult &b)
{
    return a.sent == b.sent && a.logRows == b.logRows && a.state == b.state;
}

static void smartBeaconSpeedRange()
{
    const auto check = [](int32_t centiKnots, uint16_t high, uint16_t expected) {
        reset();
        config.trk_smartbeacon = true;
        config.trk_hspeed = high;
        auto fix = publication.value;
        fix.speedCentiKnots = centiKnots;
        fix.courseDeg = 0;
        publishFix(fix);
        tickTimer.restart(nowMs, 0);
        trackerTick();
        assert(SB_SPEED == expected);
        assert(tx_interval == (expected ? config.trk_maxinterval : config.trk_slowinterval));

        // Loss of quality decays the full previous speed by one.
        fix.qualityValid = false;
        publishFix(fix);
        nowMs += 1000;
        trackerTick();
        assert(SB_SPEED_OLD == expected && SB_SPEED == (expected ? expected - 1 : 0));
    };
    check(13800, 100, 255);
    check(13850, 100, 256);
    check(54000, 1000, 1000);
    check(INT32_MAX, 1000, UINT16_MAX);
    check(-100, 100, 0);
}

// SmartBeacon uses SAT/HDOP and speed/course only while their validity bits
// say they are current readings. An aged-out fix is published as
// valid = false with the receiver values kept, which APRS handles like a
// lost fix did before the age rule.
static void validityBitsGateSmartBeacon()
{
    // Quality is current, motion is not: the old speed is dropped, the stale
    // course stays out of corner pegging, no stop beacon, slow interval.
    reset();
    config.trk_smartbeacon = true;
    auto fix = publication.value;
    fix.motionValid = false;
    fix.courseDeg = 200;
    publishFix(fix);
    tickTimer.restart(nowMs, 0);
    tx_counter = 20;
    SB_SPEED = SB_SPEED_OLD = 40;
    SB_HEADING = last_heading = 10;
    trackerTick();
    assert(SB_SPEED == 0 && SB_HEADING == 10 && tx_interval == config.trk_slowinterval);
    assert(EVENT_TX_POSITION == 0 && packets.empty());
    // The same pass with current motion pegs the corner.
    reset();
    config.trk_smartbeacon = true;
    fix.motionValid = true;
    publishFix(fix);
    tickTimer.restart(nowMs, 0);
    tx_counter = 20;
    SB_SPEED = SB_SPEED_OLD = 40;
    SB_HEADING = last_heading = 10;
    trackerTick();
    assert(SB_SPEED == 46 && SB_HEADING == 200 && packets.size() == 1);

    // Placeholder or aged SAT/HDOP fails the quality gate even when the kept
    // values would pass: no interval beacon, and the speed decays.
    reset();
    config.trk_smartbeacon = true;
    fix = publication.value;
    fix.qualityValid = false;
    publishFix(fix);
    tickTimer.restart(nowMs, 0);
    tx_counter = 70;
    SB_SPEED = 8;
    trackerTick();
    assert(SB_SPEED == 7 && SB_HEADING == 0 && EVENT_TX_POSITION == 0 && packets.empty());

    const auto lost = runWire([](auto &fix) { fix.valid = false; });
    const auto aged = runWire([](auto &fix) {
        fix.valid = fix.altitudeValid = fix.qualityValid = fix.motionValid = false;
    });
    assert(lost.sent == aged.sent && lost.logRows == aged.logRows);
    const auto current = runWire([](auto &) {});
    assert(!sameWire(current, aged));
}

// One tracker beacon on the first point (no previous position) with the
// publication changed by `mutate`.
template <class Mutate>
static String firstBeacon(bool compress, uint8_t miceType, Mutate mutate)
{
    reset();
    config.trk_compress = compress;
    config.trk_mice_type = miceType;
    auto fix = publication.value;
    mutate(fix);
    publishFix(fix);
    EVENT_TX_POSITION = 1;
    trackerTick();
    assert(packets.size() == 1);
    return packets[0];
}

// Known-answer wire for the SAT/HDOP and speed/course validity bits.
static void validityBitsShapeWire()
{
    // Compressed, normal course/speed form: the T byte (last before the
    // comment) is '_' (0x3e: current GNSS fix) only with a current SAT
    // reading of more than three, else '?' (0x1e).
    const auto keep = [](auto &) {};
    const auto noQuality = [](auto &fix) { fix.qualityValid = false; };
    const auto fewSats = [](auto &fix) { fix.quality.satellites = 3; };
    assert(firstBeacon(true, 8, keep) == "N0TRK>APE32A:!/Go>4gimE>7K_Track");
    assert(firstBeacon(true, 8, noQuality) == "N0TRK>APE32A:!/Go>4gimE>7K?Track");
    assert(firstBeacon(true, 8, fewSats) == "N0TRK>APE32A:!/Go>4gimE>7K?Track");
    const auto slowNoQuality = [](auto &fix) { fix.speedCentiKnots = 0; fix.qualityValid = false; };
    const auto slow = [](auto &fix) { fix.speedCentiKnots = 0; };
    // Stopped with altitude: the cs bytes carry the altitude ("<*", T 'Q')
    // only for a GNSS fix; otherwise the encoder sends its range form.
    assert(firstBeacon(true, 8, slow) == "N0TRK>APE32A:!/Go>4gimE><*QTrack");
    assert(firstBeacon(true, 8, slowNoQuality) == "N0TRK>APE32A:!/Go>4gimE>{+!Track");

    const auto noMotion = [](auto &fix) { fix.motionValid = false; };
    const auto noMotionNoAltitude = [](auto &fix) {
        fix.motionValid = false;
        fix.altitudeValid = false; // The aged value is still in the snapshot.
    };
    // First point without a motion reading: nothing to derive from either.
    // Compressed: speed 0 selects the altitude form when there is one, else
    // c = s = ' ' (no course/speed), T unchanged.
    assert(firstBeacon(true, 8, noMotion) == "N0TRK>APE32A:!/Go>4gimE><*QTrack");
    assert(firstBeacon(true, 8, noMotionNoAltitude) == "N0TRK>APE32A:!/Go>4gimE>  _Track");
    // Mic-E speed/course bytes: 25 kn / 91 deg "nRw", course 0 (unknown) and
    // speed 0 "l \x1c".
    assert(firstBeacon(true, 1, keep) == "N0TRK>13PWT1:`l_EnRw>/\"4A}Track");
    assert(firstBeacon(true, 1, noMotion) == "N0TRK>13PWT1:`l_El \x1c>/\"4A}Track");

    const auto altitudeOff = [](auto &) { config.trk_altitude = false; };
    const auto stale = [](auto &fix) { fix.altitudeValid = false; };
    assert(firstBeacon(true, 1, altitudeOff) == "N0TRK>13PWT1:`l_EnRw>/Track");
    assert(firstBeacon(true, 1, stale) == firstBeacon(true, 1, altitudeOff));
    assert(firstBeacon(false, 8, stale) == "N0TRK>APE32A:!1307.41N/10007.41E>091/025Track");
    assert(firstBeacon(false, 8, altitudeOff) == firstBeacon(false, 8, stale));

    const auto fixedOff = [](auto &) { config.trk_gps = config.trk_altitude = false; };
    assert(firstBeacon(false, 8, fixedOff) == "N0TRK>APE32A:!1315.00S/10030.00E>Track");
    const auto fixedMice = firstBeacon(true, 1, [](auto &) { config.trk_gps = false; });
    const auto fixedMiceOff = firstBeacon(true, 1, fixedOff);
    assert(fixedMice.find("\"4A}Track") == fixedMice.size() - 9);
    assert(fixedMiceOff == fixedMice.substr(0, fixedMice.size() - 9) + "Track");

    // Uncompressed: the CSE/SPD extension "091/025" is omitted without a
    // motion reading; the altitude extension follows the symbol directly.
    assert(firstBeacon(false, 8, keep) == "N0TRK>APE32A:!1307.41N/10007.41E>091/025/A=000138Track");
    assert(firstBeacon(false, 8, noMotion) == "N0TRK>APE32A:!1307.41N/10007.41E>/A=000138Track");
}

static void coherentReports()
{
    for (auto tick : {igateTick, digiTick})
    {
        reset();
        tick();
        assert(packets.size() == 1);
        String expected = packets.front();
        const auto altitude = expected.find("/A=000138");
        assert(altitude != String::npos);
        expected.erase(altitude, 9);

        reset();
        publication.value.altitudeValid = false;
        assert(publication.value.valid && publication.value.altitudeCm > 0);
        tick();
        assert(packets.size() == 1 && packets.front() == expected);
        assert(logs.size() == 1 && !logs.front().altitudeValid);

        reset();
        config.igate_gps = config.digi_gps = false;
        publication.value.altitudeValid = false;
        tick();
        assert(packets.size() == 1 && packets.front().find("/A=000139") != String::npos);
    }

    for (auto tick : {trackerTick, igateTick, digiTick})
    {
        reset();
        const auto fix = publication.value;
        EVENT_TX_POSITION = 1;
        if (tick == trackerTick)
        {
            tickTimer.restart(nowMs, 0);
            config.trk_smartbeacon = true;
        }
        tick();
        const auto expected = packets;
        assert(expected.size() == 1);
        assert(copies == 1 && logs.size() == 1);
        reset();
        EVENT_TX_POSITION = 1;
        if (tick == trackerTick)
        {
            tickTimer.restart(nowMs, 0);
            config.trk_smartbeacon = true;
        }
        mutateAfterCopy = true;
        tick();
        assert(!mutateAfterCopy && publication.value.latitude != fix.latitude);
        assert(packets == expected && copies == 1 && logs.size() == 1);
        const auto &log = logs.front();
        assert(log.latitude == fix.latitude && log.longitude == fix.longitude &&
               log.altitudeCm == fix.altitudeCm && log.courseDeg == fix.courseDeg &&
               log.speedCentiKnots == fix.speedCentiKnots &&
               log.quality.satellites == fix.quality.satellites);
    }

    // One read per pass: a tick that is not due reads nothing, and the beacon
    // reuses the read of the tick in the same pass.
    reset();
    trackerTick();
    assert(copies == 0 && packets.empty());
    ++nowMs;
    trackerTick();
    assert(copies == 1 && packets.empty());
    trackerTick();
    assert(copies == 1 && packets.empty());
    EVENT_TX_POSITION = 1;
    trackerTick();
    assert(copies == 2 && packets.size() == 1 && logs.size() == 1);

    busyDefers();
    emptyMatchesNoFix();
    smartBeaconSpeedRange();
    validityBitsGateSmartBeacon();
    validityBitsShapeWire();

    // Fixed IGate and Digi beacons never read GNSS. The fixed tracker reads
    // it once for the Mic-E altitude.
    reset();
    config.trk_gps = config.igate_gps = config.digi_gps = false;
    positionStatus = fw::data::ReadStatus::Empty;
    EVENT_TX_POSITION = 1;
    trackerTick();
    igateTick();
    digiTick();
    assert(copies == 1 && packets.size() == 3 && logs.size() == 3);
    for (const auto &row : logs)
        assert(row.source == fw::position::Source::Fixed && row.speedCentiKnots == 0 &&
               row.courseDeg == 0 && row.latitude == config.trk_lat);

    // The fixed IGate row follows the IGate log flag, not the tracker flag.
    reset();
    config.igate_gps = false;
    config.log = LOG_TRACKER | LOG_DIGI;
    igateTick();
    assert(packets.size() == 1 && logs.empty());
    reset();
    config.igate_gps = false;
    config.log = LOG_IGATE;
    igateTick();
    assert(packets.size() == 1 && logs.size() == 1 &&
           logs[0].source == fw::position::Source::Fixed);
    fprintf(stderr, "APRS position snapshot and deadline checks passed\n");
}

// The popup shows the whole station name and the interval of the role.
static void popups()
{
    reset();
    EVENT_TX_POSITION = 1;
    strcpy(config.trk_mycall, "W1ABCDEFG");
    config.trk_ssid = 15;
    trackerTick();
    assert(popupName == "W1ABCDEFG-15" && popupName.size() < sizeof(txDisp::name));
    reset();
    EVENT_TX_POSITION = 1;
    strcpy(config.trk_item, "BALLOON 1");
    trackerTick();
    assert(popupName == "BALLOON 1");

    // The popup carries the identity that went on the air.
    for (const bool timestamp : {false, true})
    {
        reset();
        config.trk_timestamp = timestamp;
        strcpy(config.trk_item, "A!_");
        EVENT_TX_POSITION = 1;
        trackerTick();
        assert(popupName == (timestamp ? "A!_" : "A--"));
        assert(packets.size() == 1);
        assert(packets[0].find(timestamp ? ":;A!_      *" : ":)A--!") != String::npos);
    }
    reset();
    strcpy(config.trk_item, "AB");
    EVENT_TX_POSITION = 1;
    trackerTick();
    assert(popupName == "N0TRK" && packets.size() == 1 && packets[0].find(":!") != String::npos);

    // Every role shows its own interval.
    for (const bool gps : {true, false})
    {
        reset();
        config.trk_gps = config.igate_gps = config.digi_gps = gps;
        const std::string text = gps ? "POSITION GPS\nINTERVAL " : "POSITION FIX\nINTERVAL ";
        EVENT_TX_POSITION = 1;
        trackerTick();
        // That of the tracker also shows its speed and course.
        assert(gps ? popupText.find("INTERVAL 60s") != String::npos : popupText == text + "60s");
        igateTick();
        assert(popupName == "TX IGATE" && popupText == text + "30s");
        digiTick();
        assert(popupName == "TX DIGI POS" && popupText == text + "40s");
    }
}

// A second report from the same place has no direction, not even north. Only
// Mic-E tells the two apart: zero is an unknown course there.
static void standingStill()
{
    for (const bool moved : {false, true})
    {
        reset();
        config.trk_compress = true;
        config.trk_mice_type = 1;
        auto fix = publication.value;
        fix.motionValid = false; // Course and speed from the way.
        publishFix(fix);
        LastLat = fix.latitude - (moved ? 0.001 : 0); // To the north.
        LastLng = fix.longitude;
        lastTimeStamp = nowSec - 20;
        EVENT_TX_POSITION = 1;
        trackerTick();
        assert(packets.size() == 1);
        const auto info = packets[0].find(':') + 1;
        assert(info != 0 && packets[0].size() > info + 7);
        int course = (packets[0][info + 5] - 28) % 10 * 100 + packets[0][info + 6] - 28;
        if (course >= 400)
            course -= 400;
        assert(course == (moved ? 360 : 0));
    }
}

int main()
{
    stableReports();
    coherentReports();
    popups();
    standingStill();
}
