#include "config.h"
#include "config_persistence.h"
#include "sensors/monitor.h"
#include "display/driver.h"
#include "display/ui.h"

#include <cassert>
#include <cstdarg>
#include <limits>
#include <string>

using fw::data::ReadStatus;

Configuration config{};
DisplayMock display;
int FreeSansBold9pt7b = 0;

namespace {

bool lockAvailable = true;
bool mutexCreated = true;
bool settingsHeld = false;
int versionReads = 0;
int copies = 0;
int readAttempts = 0;
uint32_t requestedVersion = 5;
fw::sensor::SampleSnapshot published{};
uint16_t overdueRows = 0;
ReadStatus status = ReadStatus::Ok;
std::string trace;
int cursorX = 0;
int cursorY = 0;

enum class Mutation { None, AfterSettings, AfterCopy, DuringFormat };
Mutation mutation = Mutation::None;
bool mutated = false;

void mutate()
{
    assert(!settingsHeld && !mutated);
    mutated = true;
    ++requestedVersion;
    published.value.inputsVersion = requestedVersion;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        auto &settings = config.sensor[i];
        settings.enable = !settings.enable;
        std::snprintf(settings.parm, sizeof(settings.parm), "New%u", i);
        std::snprintf(settings.unit, sizeof(settings.unit), "n%u", i);
        published.value.sample[i] += 1000;
    }
}

void reset()
{
    lockAvailable = true;
    mutexCreated = true;
    settingsHeld = false;
    versionReads = copies = readAttempts = 0;
    requestedVersion = 5;
    status = ReadStatus::Ok;
    trace.clear();
    mutation = Mutation::None;
    mutated = false;
    published = {};
    overdueRows = 0;
    published.value.inputsVersion = requestedVersion;
    published.value.visible = 0xffff & ~(1u << 3);
    published.revision = 1;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        auto &settings = config.sensor[i];
        settings.enable = i != 4;
        std::snprintf(settings.parm, sizeof(settings.parm), "Row%u", i);
        std::snprintf(settings.unit, sizeof(settings.unit), "u%u", i);
        published.value.sample[i] = 10.25 + i;
    }
    config.sensor[2].type = SENSOR_CURRENT;
}

void checkCapture(bool settingsBusy)
{
    assert(!settingsHeld);
    assert(readAttempts == 1);
    assert(versionReads == (settingsBusy ? 0 : 1));
    assert(copies == (settingsBusy ? 0 : 1));
}

int count(const std::string &text, const std::string &token)
{
    int matches = 0;
    for (size_t pos = 0; (pos = text.find(token, pos)) != std::string::npos; pos += token.size())
        ++matches;
    return matches;
}

std::string number(bool known, double value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%.2f", value);
    return known ? text : "--";
}

// The view of the Web API, which has the averages too.
std::string renderWeb()
{
    fw::sensor::DetailedMonitor monitor;
    fw::sensor::captureMonitor(monitor);
    if (mutation == Mutation::DuringFormat)
        mutate();
    std::string page;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        const auto &label = monitor.labels[i];
        const auto &row = monitor.snapshot.value.rows[i];
        page += std::to_string(i) + "-" + label.parm + (label.enabled ? "" : " disabled>") +
                " value=\"" + number(monitor.sampleValid(i), row.sample) + "\"" +
                " average=\"" + number(monitor.averageValid(i), row.average) + "\" " + label.unit + "\n";
    }
    assert(!monitor.sampleValid(SENSOR_NUMBER) && !monitor.averageValid(SENSOR_NUMBER));
    return page;
}

std::string renderDisplay()
{
    assert(sensorDisp());
    return trace;
}

#if defined(SSD1306_72x40)
constexpr int displayedRows = 4;
const char *expectedDisplay =
    "18,0 [SENSOR]\n"
    "0,8 [1:]\n29,8 [10.25u0]\n"
    "0,16 [2:]\n29,16 [11.25u1]\n"
    "0,24 [3:]\n23,24 [12.250u2]\n"
    "0,32 [4:]\n59,32 [--]\n"
    "flush\n";
#elif defined(OLED)
constexpr int displayedRows = 5;
const char *expectedDisplay =
    "20,7 [SENSOR]\n119,7 [7]\n"
    "2,18 [Row0]\n84,18 [10.25u0]\n"
    "2,27 [Row1]\n84,27 [11.25u1]\n"
    "2,36 [Row2]\n78,36 [12.250u2]\n"
    "2,45 [Row3]\n114,45 [--]\n"
    "2,54 [Row5]\n84,54 [15.25u5]\n"
    "flush\n";
#else
constexpr int displayedRows = 6;
const char *expectedDisplay =
    "35,7 [SENSOR]\n150,7 [7]\n"
    "2,18 [Row0]\n116,18 [10.25u0]\n"
    "2,27 [Row1]\n116,27 [11.25u1]\n"
    "2,36 [Row2]\n110,36 [12.250u2]\n"
    "2,45 [Row3]\n146,45 [--]\n"
    "2,54 [Row5]\n116,54 [15.25u5]\n"
    "2,63 [Row6]\n116,63 [16.25u6]\n"
    "flush\n";
#endif

// Row 3 has no reading, row 4 is disabled and only even rows have an average.
std::string expectedWeb()
{
    std::string page;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        const bool valid = i != 3 && i != 4;
        const std::string row = std::to_string(i);
        page += row + "-Row" + row + (i == 4 ? " disabled>" : "") +
                " value=\"" + (valid ? std::to_string(10 + i) + ".25" : "--") + "\"" +
                " average=\"" + (valid && i % 2 == 0 ? std::to_string(20 + i) + ".25" : "--") + "\" u" + row + "\n";
    }
    return page;
}

void checkAllUnavailable(const std::string &output, bool web, bool settingsBusy = false)
{
    if (web)
    {
        assert(count(output, "value=\"--\"") == SENSOR_NUMBER);
        assert(count(output, " disabled>") == (settingsBusy ? SENSOR_NUMBER : 1));
        assert(count(output, "-Row") == (settingsBusy ? 0 : SENSOR_NUMBER));
    }
    else
    {
        assert(count(output, "[--]") == (settingsBusy ? 1 : displayedRows));
        assert(output.find("10.25u0") == std::string::npos);
    }
}

void checkRender(std::string (*render)(), bool web, const std::string &expected)
{
    reset();
    assert(render() == expected);
    checkCapture(false);

    for (Mutation when : {Mutation::AfterCopy, Mutation::DuringFormat})
    {
        reset();
        mutation = when;
        assert(render() == expected);
        assert(mutated);
        checkCapture(false);
    }

    for (ReadStatus failure : {ReadStatus::Busy, ReadStatus::Empty, ReadStatus::ConfigChanged})
    {
        reset();
        status = failure;
        checkAllUnavailable(render(), web);
        checkCapture(false);
    }

    reset();
    lockAvailable = false;
    checkAllUnavailable(render(), web, true);
    checkCapture(true);

    reset();
    mutexCreated = false;
    lockAvailable = false;
    assert(render() == expected);
    checkCapture(false);

    reset();
    mutation = Mutation::AfterSettings;
    checkAllUnavailable(render(), web);
    assert(mutated);
    checkCapture(false);

    reset();
    requestedVersion = 0;
    checkAllUnavailable(render(), web);
    checkCapture(false);

    reset();
    published.value.visible = 0;
    checkAllUnavailable(render(), web);
    checkCapture(false);

    reset();
    published.value.sample[0] = 0.0;
    published.value.sample[1] = std::numeric_limits<double>::quiet_NaN();
    const std::string output = render();
    assert(output.find(web ? "value=\"0.00\"" : "[0.00u0]") != std::string::npos);
    assert(output.find("nan") == std::string::npos);
    assert(count(output, web ? "value=\"--\"" : "[--]") == (web ? 3 : 2));
    checkCapture(false);

    reset();
    std::memset(config.sensor[0].parm, 'p', sizeof(config.sensor[0].parm));
    std::memset(config.sensor[0].unit, 'u', sizeof(config.sensor[0].unit));
    const std::string fullWidth = render();
    assert(fullWidth.find("10.25") != std::string::npos);
    assert(fullWidth.find("uuuuuuuuuu") != std::string::npos);
    if (web)
        assert(fullWidth.find("-ppppppppppppppp value") != std::string::npos);
    checkCapture(false);
}

} // namespace

namespace fw::settings {

Edit::Edit(bool wait)
{
    assert(!wait);
    assert(!settingsHeld);
    ++readAttempts;
    locked_ = mutexCreated && lockAvailable;
    settingsHeld = locked_;
}

Edit::~Edit()
{
    if (locked_)
    {
        assert(settingsHeld);
        settingsHeld = false;
        if (mutation == Mutation::AfterSettings)
            mutate();
    }
}

bool editsAvailable()
{
    return mutexCreated;
}

} // namespace fw::settings

namespace fw::sensor {

uint16_t servedRows(const SensorInfo (&)[SENSOR_NUMBER]) { return 0x3ff; }

uint32_t requestedInputsVersion()
{
    assert(settingsHeld || !mutexCreated);
    ++versionReads;
    return requestedVersion;
}

template <class Copy>
ReadStatus copyPublished(uint32_t version, Copy copy)
{
    assert(!settingsHeld);
    ++copies;
    if (status != ReadStatus::Ok)
        return status;
    if (published.value.inputsVersion != version)
        return ReadStatus::ConfigChanged;
    copy();
    if (mutation == Mutation::AfterCopy)
        mutate();
    return ReadStatus::Ok;
}

ReadStatus copyCurrent(SampleSnapshot &out, uint32_t version)
{
    return copyPublished(version, [&] {
        out = published;
        out.value.visible &= ~overdueRows;
    });
}

ReadStatus copyLatest(SensorSnapshot &out, uint32_t version)
{
    return copyPublished(version, [&] {
        out = {};
        out.value.visible = published.value.visible;
        out.value.averaged = 0x5555;
        for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
        {
            out.value.rows[i].sample = published.value.sample[i];
            out.value.rows[i].average = published.value.sample[i] + 10;
        }
    });
}

} // namespace fw::sensor

void DisplayMock::setCursor(int x, int y)
{
    if (smallPanel)
        assert(y >= 0 && y + 8 <= SCREEN_HEIGHT);
    cursorX = x;
    cursorY = y;
}

void DisplayMock::print(const String &text)
{
    assert(!settingsHeld);
    trace += std::to_string(cursorX) + "," + std::to_string(cursorY) + " [" + text + "]\n";
    if (mutation == Mutation::DuringFormat && !mutated && text == "10.25u0")
        mutate();
}

void DisplayMock::printf(const char *format, int value)
{
    char text[32];
    std::snprintf(text, sizeof(text), format, value);
    print(text);
}

bool flushDisplay()
{
    assert(!settingsHeld);
    trace += "flush\n";
    return true;
}

int main()
{
    checkRender(renderDisplay, false, expectedDisplay);
    checkRender(renderWeb, true, expectedWeb());

    // An overdue reading is a missing one on the screen. The web page shows it and its age.
    reset();
    overdueRows = 1;
    const std::string screen = renderDisplay();
    assert(count(screen, "[--]") == 2 && screen.find("10.25u0") == std::string::npos);
    assert(renderWeb() == expectedWeb());
    overdueRows = 0;
    trace.clear();
    assert(renderDisplay() == expectedDisplay);

    reset();
    fw::sensor::Monitor monitor;
    fw::sensor::captureMonitor(monitor);
    assert(monitor.sampleValid(0));
    assert(!monitor.sampleValid(3));
    assert(!monitor.sampleValid(4));
    assert(!monitor.sampleValid(SENSOR_NUMBER));

    lockAvailable = false;
    fw::sensor::captureMonitor(monitor);
    assert(!monitor.labelsAvailable);
    assert(!monitor.readingsAvailable);
    assert(!monitor.sampleValid(0));
    assert(monitor.labels[0].parm[0] == '\0' && monitor.labels[0].unit[0] == '\0');

    std::printf("sizeof(Monitor)=%zu sizeof(SampleSnapshot)=%zu\n",
                sizeof(fw::sensor::Monitor), sizeof(fw::sensor::SampleSnapshot));
}
