// One report per special case of a setting or reading, as it goes on the air.
#include "main.h"
#include "adapter.h"
#include "aprs/beacon.h"
#include <parse_aprs.h>
#include <cassert>
#include <string>

Configuration config;
double LastLat, LastLng;
time_t lastTimeStamp;
std::atomic<uint16_t> SB_SPEED{0};

extern "C" {
time_t __wrap_time(time_t *) { return 1766400000; }
void *__real_malloc(size_t);
void *__real_realloc(void *, size_t);
void *__real_calloc(size_t, size_t);
void *__wrap_malloc(size_t n) { return __real_malloc(n); }
void *__wrap_realloc(void *p, size_t n) { return __real_realloc(p, n); }
void *__wrap_calloc(size_t n, size_t s) { return __real_calloc(n, s); }
char *utoa(unsigned n, char *s, int) { sprintf(s, "%u", n); return s; }
char *itoa(int n, char *s, int) { sprintf(s, "%d", n); return s; }
}

uint32_t millis() { return 1000; }

static void setup(bool compress = false, uint8_t mice = 8)
{
    config = {};
    strcpy(config.trk_mycall, "N0CALL");
    strcpy(config.igate_mycall, "N0CALL");
    strcpy(config.digi_mycall, "N0CALL");
    config.trk_ssid = 9;
    config.trk_compress = compress;
    config.trk_mice_type = mice;
    config.trk_altitude = mice < 8;
    strcpy(config.trk_symbol, "/>");
    strcpy(config.trk_comment, "Test");
    LastLat = LastLng = 0; // The first report after start.
    lastTimeStamp = 0;
}

constexpr double noReading = -1;

static std::string report(double knots)
{
    fw::position::PositionData fix{};
    fix.source = fw::position::Source::Gnss;
    fix.valid = fix.qualityValid = fix.altitudeValid = true; // Sea level.
    fix.motionValid = knots != noReading;
    fix.latitude = 13.75;
    fix.longitude = 100.5;
    fix.courseDeg = 88;
    fix.speedCentiKnots = knots * 100;
    fix.quality = {8, 90};
    return trackerLine(fix, "").c_str();
}

static void check(const std::string &line, const std::string &expected)
{
    if (line == expected)
        return;
    fprintf(stderr, "expected '%s'\n     got '%s'\n", expected.c_str(), line.c_str());
    exit(1);
}

static void compressedTime()
{
    setup(true);
    config.trk_timestamp = true;
    check(report(36), "N0CALL-9>APE32A:/221040z/GRNOgrNO>7P_Test");
    strcpy(config.trk_item, "LEADER");
    LastLat = LastLng = 0;
    check(report(36), "N0CALL-9>APE32A:;LEADER   *221040z/GRNOgrNO>7P_Test");
}

static void digitOverlay()
{
    setup(true);
    strcpy(config.trk_symbol, "3>");
    check(report(36), "N0CALL-9>APE32A:!dGRNOgrNO>7P_Test");
    setup();
    strcpy(config.trk_symbol, "3>");
    check(report(36), "N0CALL-9>APE32A:!1345.00N310030.00E>088/036Test");
}

static void highSpeed()
{
    setup(true, 7);
    check(report(199), "N0CALL-9>QSTUP0:`l:\x1c\x7fzt>/\"3r}Test");
    setup(true, 7);
    check(report(250), "N0CALL-9>QSTUP0:`l:\x1c\x35 t>/\"3r}Test");
    setup(true, 7);
    check(report(799), "N0CALL-9>QSTUP0:`l:\x1c\x6bzt>/\"3r}Test");
    setup(true, 7);
    check(report(800), "N0CALL-9>QSTUP0:`l:\x1cl \x1c>/\"3r}Test");
    // Without a reading a later report takes the speed from the way since the last
    // one: 0.02 degrees north in 20 s are 2.22 km and 216 knots. 0.1 are 1,080.
    setup(true, 7);
    LastLat = 13.73;
    LastLng = 100.5;
    lastTimeStamp = 1766400000 - 20;
    check(report(noReading), "N0CALL-9>QSTUP0:`l:\x1c\x31_X>/\"3r}Test");
    setup(true, 7);
    LastLat = 13.65;
    LastLng = 100.5;
    lastTimeStamp = 1766400000 - 20;
    check(report(noReading), "N0CALL-9>QSTUP0:`l:\x1cl \x1c>/\"3r}Test");
    setup();
    check(report(999), "N0CALL-9>APE32A:!1345.00N/10030.00E>088/999Test");
    setup();
    check(report(1200), "N0CALL-9>APE32A:!1345.00N/10030.00E>Test");
}

// The report after one at 13.75 degrees minus the way north, so many seconds ago.
static std::string next(double way, int seconds, double knots)
{
    LastLat = 13.75 - way;
    LastLng = 100.5;
    lastTimeStamp = 1766400000 - seconds;
    return report(knots);
}

static void laterSpeed()
{
    // The receiver knows the speed. The way does not count, however long.
    for (const double way : {0.0, 0.001, 0.45, 5.0})
        for (const int seconds : {0, 5, 11, 3600})
        {
            setup(true);
            check(next(way, seconds, 36), "N0CALL-9>APE32A:!/GRNOgrNO>7P_Test");
            setup(true, 7);
            check(next(way, seconds, 36), "N0CALL-9>QSTUP0:`l:\x1co\\t>/\"3r}Test");
        }
    // Without its reading the way gives course and speed: 0.02 degrees in 200 s.
    setup(true);
    check(next(0.02, 200, noReading), "N0CALL-9>APE32A:!/GRNOgrNO>!I_Test");
    // Unknown is left out, not sent as 0: 10 s or less, more than 50 km, or a
    // clock that was set back.
    setup(true);
    check(next(0.001, 10, noReading), "N0CALL-9>APE32A:!/GRNOgrNO>  _Test");
    setup(true);
    check(next(0.5, 240, noReading), "N0CALL-9>APE32A:!/GRNOgrNO>  _Test");
    setup(true);
    check(next(0.001, -60, noReading), "N0CALL-9>APE32A:!/GRNOgrNO>  _Test");
    setup(true);
    check(next(0, 60, noReading), "N0CALL-9>APE32A:!/GRNOgrNO>!!_Test"); // It stands.
}

static void fixedAltitude()
{
    setup(true, 7);
    config.trk_lat = 13.75;
    config.trk_lon = 100.5;
    config.trk_alt = 61;
    check(fixedTrackerLine("").c_str(), "N0CALL-9>QSTUP0:`l:\x1cl \x1c>/\"4T}Test");
}

static void emptyPath()
{
    setup();
    config.trk_path = 13;
    check(report(36), "N0CALL-9>APE32A:!1345.00N/10030.00E>088/036Test");
    LastLat = LastLng = 0;
    strcpy(config.path[0], "WIDE1-1,WIDE2-1");
    check(report(36), "N0CALL-9>APE32A,WIDE1-1,WIDE2-1:!1345.00N/10030.00E>088/036Test");
}

static void emptySymbol()
{
    setup();
    config.trk_symbol[0] = config.igate_symbol[0] = config.digi_symbol[0] = 0;
    check(report(36), "N0CALL-9>APE32A:!1345.00N/10030.00E[088/036Test");
    check(igateLine(13.75, 100.5, 0, "").c_str(), "N0CALL>APE32L:!1345.00NL10030.00Ez");
    check(digiLine(13.75, 100.5, 0, "").c_str(), "N0CALL>APE32L:!1345.00NL10030.00E#");
}

int main()
{
    compressedTime();
    digitOverlay();
    highSpeed();
    laterSpeed();
    fixedAltitude();
    emptyPath();
    emptySymbol();
    puts("Known report lines passed");
}
