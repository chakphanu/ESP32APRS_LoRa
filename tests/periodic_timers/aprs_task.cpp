// The schedules of taskAPRS (src/aprs/task.cpp without the reception) on a simulated
// 32 bit millis(). Host only; the stage writes the parts of task.cpp.
#include "millis_timer.h"
#include <radio_policy.h>
#include <assert.h>
#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <string_view>
#include <time.h>
#include <vector>
#include "config.h"
#include "aprs/intervals.h"
#include "aprs/telemetry_frame.h"
#include "aprs/uplink.h"

#define log_d(...) ((void)0)
#define log_w(...) ((void)0)
#define random mockRandom
#define OUTPUT 1
#define HIGH 1
#define portTICK_PERIOD_MS 1
#define ACTIVATE_TRACKER 1
#define ACTIVATE_IGATE 2
#define ACTIVATE_DIGI 4
#define ACTIVATE_WX 8
#define ACTIVATE_TELEMETRY 16
#define KISS_MAX_PACKET_LEN 400
#define RF_CHANNEL 1
#define TXCH_RF 0
#define TXCH_DIGI 1
#define LOG_TRACKER 1
#define LOG_IGATE 2
#define LOG_DIGI 4

enum Kind
{
    Message, TrackerStatus, Tracker, IgateStatus, Igate, DigiStatus, Digi, Weather, Average, Names, Data, kinds
};
static const char *const names[kinds] = {"message", "tracker status", "tracker", "igate status", "igate",
                                         "digi status", "digi", "weather", "weather average",
                                         "telemetry names", "telemetry data"};
static std::vector<uint64_t> fired[kinds];

// The clock: elapsed since the start of the device, millis() is its low 32 bits.
static uint32_t boot;
static uint64_t elapsed;
static uint32_t millis() { return boot + static_cast<uint32_t>(elapsed); }
static uint32_t micros() { return millis() * 1000u; }
static void note(Kind kind) { fired[kind].push_back(elapsed); }

struct Finished
{
};
static void (*script)();
static void vTaskDelay(int)
{
    elapsed += 10;
    script();
}

struct String : std::string
{
    bool reserve(size_t) { return true; }
};
static void pinMode(int, int) {}
static void digitalWrite(int, int) {}
static long mockRandom(long) { return 0; }
struct AX25Call
{
    char call[7];
    uint8_t ssid;
};
struct AX25Msg
{
    AX25Call src, dst;
    uint8_t info[10];
    size_t len;
};
struct DigiKey
{
    static DigiKey from(const AX25Msg &) { return {}; }
};
struct txQueueType
{
    char Info[300];
};
static struct txDisp
{
    char name[20];
} txDisp;
static struct
{
    uint16_t Sequence;
} systemTLM;
static struct
{
    unsigned dropCount, digiCount;
} status;
static std::atomic<uint8_t> Sleep_Activate;
static char EVENT_TX_POSITION;
static std::atomic<uint16_t> SB_SPEED{0};
static uint16_t SB_SPEED_OLD;
static int16_t SB_HEADING, last_heading;
static uint16_t tx_interval, TLM_SEQ, IGATE_TLM_SEQ, DIGI_TLM_SEQ;
static unsigned int tx_counter;
static bool AFSKInitAct;
static void smartbeacon() {}
static std::atomic<bool> igateBeaconRequest{false};

struct StationPosition
{
    float lat, lon, alt;
};

static unsigned wxRefusals, wxLogs, wxSamples, wxDisplays, wxGeneration;
static uint8_t wxChannels = 1;
static bool wxOversize;
static std::vector<uint64_t> wxAttempts;
static std::vector<std::string> wxPackets;

namespace fw {
namespace settings {
static uint32_t generation() { return wxGeneration; }
} // namespace settings
namespace board {
struct
{
    int radioEnable = -1;
} constexpr profile;
} // namespace board
namespace radio {
static void startRadios() {}
} // namespace radio
namespace signed_at {
static void service() {}
} // namespace signed_at
namespace display {
constexpr bool oled = true, present = false;
} // namespace display
namespace power {
static void noteStandbyActivity(unsigned long = 0) {}
} // namespace power
namespace position {
struct PositionData
{
    float latitude = 0, longitude = 0, courseDeg = 0;
    bool valid = true, altitudeValid = false, qualityValid = false, motionValid = false;
    struct
    {
        int satellites = 0;
        float hdop() const { return 0; }
    } quality;
    float altitudeM() const { return 0; }
    float speedKmh() const { return 0; }
};
static PositionData fixed(float, float, float) { return {}; }
} // namespace position
namespace storage {
struct WeatherLog
{
    int sensors, station;
    int bindings;
    size_t count;
    int columns;
};
} // namespace storage
namespace wx {
constexpr size_t fieldCount = 1;
struct ReportFrame
{
    struct
    {
        bool log = false;
        uint32_t interval = 0;
        char mycall[10] = "N0CALL";
        struct
        {
            int fields;
        } bindings;
        int columns;
        uint8_t channels = 1;
    } plan;
    int sensors, station;
    char text[500]{};
};
static ReportFrame frame;
} // namespace wx
namespace aprs {
struct HistoryWorkspace
{
};
struct LineWriter
{
    LineWriter(char *out, size_t) { *out = 0; }
    void append(const char *) {}
};
constexpr size_t tnc2Capacity = 300;
struct PositionTelemetryPlan
{
    PositionTelemetryChannels channels{};
};
template <class... A> bool capturePositionTelemetryPlan(PositionTelemetryPlan &, A...) { return true; }
static void appendPositionTelemetry(LineWriter &, uint16_t, const PositionTelemetryPlan &) {}
static bool readGnss(fw::position::PositionData &) { return true; }
struct PassPosition
{
    fw::position::PositionData value;
    const fw::position::PositionData *get() { return &value; }
};
struct WeatherAttempt
{
    fw::wx::ReportFrame *frame;
    bool planned, positioned;
    int sensors;
    size_t length;
    bool sensorsReady() const { return true; }
};
static WeatherAttempt prepareWeatherReport()
{
    auto &frame = fw::wx::frame;
    frame.plan.interval = weatherInterval();
    frame.plan.channels = wxChannels;
    frame.plan.log = true;
    strcpy(frame.plan.mycall, "WX");
    note(Weather); // One new reading and history advance.
    snprintf(frame.text, sizeof(frame.text), "WX>A:%u", unsigned(fired[Weather].size()));
    if (wxOversize)
    {
        memset(frame.text + 5, 'x', sizeof(txQueueType::Info) - 5);
        frame.text[sizeof(txQueueType::Info)] = 0;
    }
    return {&frame, true, true, 0, strlen(frame.text)};
}
static uint8_t trackerChannels() { return 1; }
static uint8_t igateChannels() { return 1; }
static uint8_t digiChannels() { return 1; }
static int trackerRoute() { return 0; }
static void appendPositionIdentity(LineWriter &, int, std::string_view, bool) {}
static void noteHeard(const AX25Msg &, int) {}
} // namespace aprs
} // namespace fw

static size_t trackerReport(const fw::position::PositionData &, std::string_view, char *, size_t) { return 0; }
static size_t fixedTrackerReport(std::string_view, char *, size_t) { return note(Tracker), 1; }
static size_t igateReport(const StationPosition &, std::string_view, char *, size_t) { return note(Igate), 1; }
static size_t digiReport(const StationPosition &, std::string_view, char *, size_t) { return note(Digi), 1; }
static bool pkgTxPush(const char *text, size_t length, int, uint8_t channels, const DigiKey * = nullptr)
{
    if (length == 1) // Position mocks.
        return true;
    assert(channels && channels == wxChannels && length == strlen(text));
    wxAttempts.push_back(elapsed);
    wxPackets.emplace_back(text, length);
    if (length >= sizeof(txQueueType::Info))
    {
        ++status.dropCount;
        return false;
    }
    if (!wxRefusals)
        return true;
    --wxRefusals;
    return false;
}
static void pushTxDisp(uint8_t, const char *title, char *text)
{
    if (!strcmp(title, "WX REPORT"))
    {
        assert(strstr(text, "WX\nDelay: "));
        ++wxDisplays;
    }
}
static void logWeather(const fw::storage::WeatherLog &) { ++wxLogs; }
static void logTracker(const fw::position::PositionData &) {}
static void logIGate(const fw::position::PositionData &) {}
static void logDigi(const fw::position::PositionData &) {}
static void sendAPRSMessageRetry() { note(Message); }
static void serviceBluetooth() {}
static void pkgTxSend() {}
static void tracker_status(const char *) { note(TrackerStatus); }
static void igate_status(const char *) { note(IgateStatus); }
static void digi_status(const char *) { note(DigiStatus); }
template <class C> static void sendTelemetry_trk_metadata(const C &) {}
template <class C> static void sendTelemetry_igate_metadata(const C &) {}
template <class C> static void sendTelemetry_digi_metadata(const C &) {}
static void sendTelemetry_0_metadata() { note(Names); }
static void sendTelemetry_0_data() { note(Data); }
static void getTelemetry_0() {}
static bool igateProcess(AX25Msg &) { return true; }
static bool aprsFeedActive() { return false; }
static bool suppressDigi(const AX25Msg &, const DigiKey &) { return true; }
static int digiProcess(AX25Msg &) { return 0; }
static int packet2Raw(String &, AX25Msg &) { return 0; }

#include "reports_enum.inc"
void reportAgain(uint8_t reports);

#include "task_head.inc"
namespace {
void publishWeather(fw::wx::ReportFrame &frame)
{
    ++wxSamples;
    strcpy(frame.text, "MQTT sample");
}
bool publishWeatherAverage()
{
    note(Average);
    strcpy(fw::wx::frame.text, "MQTT average");
    strcpy(fw::wx::frame.plan.mycall, "OTHER");
    fw::wx::frame.plan.channels = 0;
    return true;
}
#include "task_body.inc"

// Seconds. Statuses must be more than 10.
static constexpr uint32_t period[kinds] = {1, 70, 60, 80, 100, 90, 110, 120, 600, 300, 130};

static void settings()
{
    config = {};
    config.trk_en = config.igate_en = config.digi_en = config.wx_en = config.tlm0_en = true;
    config.igate_bcn = config.digi_bcn = true;
    config.msg_interval = 30;
    config.trk_sts_interval = period[TrackerStatus];
    config.trk_interval = period[Tracker];
    config.igate_sts_interval = period[IgateStatus];
    config.igate_interval = period[Igate];
    config.digi_sts_interval = period[DigiStatus];
    config.digi_interval = period[Digi];
    config.wx_interval = period[Weather];
    config.tlm0_info_interval = period[Names];
    config.tlm0_data_interval = period[Data];
}

static void run(uint32_t start, void (*steps)())
{
    wxLogs = wxSamples = wxDisplays = wxGeneration = 0;
    wxAttempts.clear();
    wxPackets.clear();
    status = {};
    Sleep_Activate = ACTIVATE_WX;
    boot = start;
    elapsed = 0;
    for (auto &list : fired)
        list.clear();
    settings();
    systemTLM = {};
    igateBeaconRequest = false;
    tx_counter = 0;
    script = steps;
    try
    {
        taskAPRS(nullptr);
    }
    catch (const Finished &)
    {
    }
}

// The shortest and the longest time allowed between two firings, in milliseconds.
static void bounds(int kind, uint64_t &low, uint64_t &high)
{
    low = period[kind] * 1000ull;
    high = low + 10;
    if (kind == Tracker) // 61 ticks of the one second tick.
        low = 61000, high = 61 * 1010;
}

static uint64_t window;
static void steady()
{
    if (elapsed >= window)
        throw Finished{};
}

// Every kind goes on at its own pace from the first firing to the end of the window.
static bool checkPace(uint32_t start, bool report)
{
    bool good = true;
    const uint64_t wrap = 0x100000000ull - start;
    if (report)
        printf("%-16s %8s %8s %10s %10s\n", "kind", "before", "after", "min gap", "max gap");
    for (int kind = 0; kind < kinds; ++kind)
    {
        uint64_t low, high, least = ~0ull, most = 0;
        bounds(kind, low, high);
        unsigned before = 0, after = 0;
        for (size_t i = 0; i < fired[kind].size(); ++i)
        {
            fired[kind][i] < wrap ? ++before : ++after;
            if (!i)
                continue;
            const uint64_t gap = fired[kind][i] - fired[kind][i - 1];
            least = gap < least ? gap : least;
            most = gap > most ? gap : most;
        }
        const bool ok = !fired[kind].empty() && least >= low && most <= high &&
                        window - fired[kind].back() <= high;
        good &= ok;
        if (report)
            printf("%-16s %8u %8u %10llu %10llu%s\n", names[kind], before, after,
                   static_cast<unsigned long long>(least), static_cast<unsigned long long>(most),
                   ok ? "" : "  WRONG");
    }
    return good;
}

// The first firing after the start, away from the wrap.
static void checkStart()
{
    window = 700000;
    run(0, steady);
    const uint64_t first[kinds] = {1000, 15000, 0, 15000, 10000, 15000, 10000,
                                   period[Weather] * 1000ull, 600000, 20000, 30000};
    for (int kind = 0; kind < kinds; ++kind)
        if (kind != Tracker)
            assert(fired[kind].front() >= first[kind] && fired[kind].front() <= first[kind] + 20);
}

// The per-row ACK timeout must not change the scan cadence. Exercise
// the first seconds of uptime and a wrap in the middle of the window.
static void checkMessageScans()
{
    window = 6100;
    for (uint32_t start : {0u, 0u - 2500})
    {
        run(start, [] {
            config.msg_interval = elapsed < 3000 ? 1 : 9999;
            steady();
        });
        assert(fired[Message].size() == 6);
        for (size_t i = 0; i < fired[Message].size(); ++i)
        {
            const uint64_t due = (i + 1) * 1000;
            assert(fired[Message][i] >= due && fired[Message][i] <= due + 10);
        }
    }
}

static unsigned changes;
// A new period counts from the next firing on, and a login to APRS-IS sends soon.
static void changed()
{
    if (elapsed == 250000)
        config.igate_interval = 200;
    if (elapsed == 800000)
    {
        config.igate_interval = period[Igate];
        igateBeaconRequest = true;
    }
    if (elapsed == 850000)
        reportAgain(IgateReports);
    if (elapsed >= 1000000)
        throw Finished{};
}
static void checkChanges(uint32_t start)
{
    run(start, changed);
    const uint64_t due[] = {10000, 110000, 210000, 310000, 510000, 710000, 810000, 880000, 980000};
    assert(fired[Igate].size() == sizeof(due) / sizeof(due[0]));
    for (size_t i = 0; i < fired[Igate].size(); ++i)
        assert(fired[Igate][i] + 20 >= due[i] && fired[Igate][i] <= due[i] + 100);
}

// Switched off for many days and on again: everything goes out at once, with no report asked.
static uint32_t offDays;
static uint64_t onAt;
static unsigned countsBefore[kinds], counterBefore;
static void switched()
{
    if (elapsed == 1000000)
        config.trk_en = config.igate_en = config.digi_en = config.wx_en = config.tlm0_en = false;
    else if (elapsed == 1000010)
    {
        for (int kind = 0; kind < kinds; ++kind)
            countsBefore[kind] = fired[kind].size();
        counterBefore = tx_counter;
        elapsed += offDays * 86400000ull;
        onAt = elapsed;
        config.trk_en = config.igate_en = config.digi_en = config.wx_en = config.tlm0_en = true;
    }
    else if (onAt && elapsed >= onAt + 10)
        throw Finished{};
}
static void checkSwitchedOn(uint32_t start)
{
    for (uint32_t days : {10, 25, 40, 60})
    {
        offDays = days;
        onAt = 0;
        run(start, switched);
        for (int kind = 0; kind < kinds; ++kind)
            if (kind != Tracker && kind != Message && fired[kind].size() != countsBefore[kind] + 1)
            {
                printf("off %u days from %u: %s silent after switch on\n", days, start, names[kind]);
                exit(1);
            }
        assert(tx_counter != counterBefore); // The tracker ticks again.
    }
}

static void queuePressure()
{
    if (elapsed == 120010)
    {
        assert(wxAttempts.size() == 1 && !wxDisplays && status.dropCount == 1);
        assert((Sleep_Activate & ACTIVATE_WX) && wxLogs == 1 && wxSamples == 1);
    }
    if (elapsed == 130010)
    {
        assert(wxDisplays == 1 && !(Sleep_Activate & ACTIVATE_WX));
        assert(wxLogs == 1 && wxSamples == 1 && fired[Weather].size() == 1);
    }
    if (elapsed > 250000)
        throw Finished{};
}

static void rejectAlongsideAverage()
{
    if (elapsed == 600000)
    {
        wxRefusals = 2;
        Sleep_Activate |= ACTIVATE_WX;
    }
    if (elapsed == 610010)
        assert(wxDisplays == 4 && (Sleep_Activate & ACTIVATE_WX));
    if (elapsed > 620000)
        throw Finished{};
}

static void changeRoute()
{
    if (elapsed == 125000)
    {
        ++wxGeneration;
        wxChannels = 2;
    }
    if (elapsed > 130000)
        throw Finished{};
}

static void disableWeather()
{
    if (elapsed == 125000)
        config.wx_en = false;
    if (elapsed == 129000)
        config.wx_en = true;
    if (elapsed > 130000)
        throw Finished{};
}

static void checkWeatherQueue()
{
    wxRefusals = 1;
    run(0u - 125000, queuePressure);
    assert((wxAttempts == std::vector<uint64_t>{120000, 130000, 250000}));
    assert((wxPackets == std::vector<std::string>{"WX>A:1", "WX>A:1", "WX>A:2"}));
    assert(wxDisplays == 2 && status.dropCount == 1 && wxSamples == 2 && wxLogs == 2);

    run(0, rejectAlongsideAverage);
    assert(fired[Average].size() == 1 && fired[Weather].size() == 5);
    assert(wxAttempts.size() == 7 && wxAttempts.back() == 620000);
    assert(wxPackets[4] == "WX>A:5" && wxPackets[5] == wxPackets[4] && wxPackets[6] == wxPackets[4]);
    assert(wxDisplays == 5 && status.dropCount == 2 && wxSamples == 5 && wxLogs == 5);

    // A local-only report completes without pretending a transmission occurred.
    wxChannels = 0;
    window = 241000;
    run(0, steady);
    assert(wxAttempts.empty() && !wxDisplays && !status.dropCount && !(Sleep_Activate & ACTIVATE_WX));
    assert(fired[Weather].size() == 2 && wxLogs == 2 && wxSamples == 2);

    wxChannels = 1;
    wxOversize = true;
    window = 141000;
    run(0, steady);
    assert(wxAttempts.size() == 1 && !wxDisplays && status.dropCount == 1 && (Sleep_Activate & ACTIVATE_WX));
    assert(wxLogs == 1 && wxSamples == 1);
    wxOversize = false;

    for (auto change : {changeRoute, disableWeather})
    {
        wxChannels = 1;
        wxRefusals = 1;
        run(0, change);
        assert((wxPackets == std::vector<std::string>{"WX>A:1", "WX>A:2"}));
        assert(wxDisplays == 1 && wxLogs == 2 && wxSamples == 2);
    }
    wxRefusals = 7;
    window = 191000;
    run(0, steady);
    assert(wxAttempts.size() == 8 && wxPackets[6] == "WX>A:1" && wxPackets[7] == "WX>A:2");
    assert(wxLogs == 2 && wxSamples == 2 && wxDisplays == 1 && status.dropCount == 7);
}

int main()
{
    checkWeatherQueue();
    checkStart();
    checkMessageScans();
    checkChanges(0);

    window = 3000000;
    run(0u - 1500000, steady);
    printf("taskAPRS, 1500 s before and after the wrap of millis()\n");
    if (!checkPace(0u - 1500000, true))
        return 1;
    checkChanges(0u - 250000);
    checkChanges(0u - 805000);

    // A deadline that ends next to the wrap: move the wrap over every millisecond of two passes.
    for (uint32_t shift = 0; shift < 20; ++shift)
        for (uint32_t at : {100000u, 610000u})
        {
            window = 1300000;
            run(0u - at - shift, steady);
            if (!checkPace(0u - at - shift, false))
            {
                checkPace(0u - at - shift, true);
                return 1;
            }
        }

    checkSwitchedOn(0);
    checkSwitchedOn(0u - 500000);
    puts("APRS task schedule tests passed");
}
