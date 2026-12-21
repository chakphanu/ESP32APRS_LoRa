#include "weather.h"
#include "config.h"
#include "config_persistence.h"
#include "aprs/tx.h"
#include "core.h"
#include "csv.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <ctime>

Configuration config{};
SensorData sen[SENSOR_NUMBER]{};
static unsigned edits, pushes, psramAttempts, internalAttempts;
static bool locked;
static bool refuseStorage = true;
static uint8_t route;
static char payload[300];

namespace fw::settings {
Edit::Edit() : Edit(true) {}
Edit::Edit(bool) {
    assert(!locked);
    ++edits;
    locked_ = locked = true;
}
Edit::~Edit() {
    assert(locked && locked_);
    locked = false;
}
} // namespace fw::settings

extern "C" time_t __wrap_time(time_t *out)
{
    assert(!locked);
    const time_t now = 1700000000;
    if (out)
        *out = now;
    return now;
}

extern "C" void *__real_calloc(size_t, size_t);
extern "C" void *__wrap_calloc(size_t count, size_t size)
{
    if (count == fw::wx::rainCapacity && size == sizeof(fw::wx::RainEntry))
    {
        assert(!locked);
        ++internalAttempts;
        if (refuseStorage)
            return nullptr;
    }
    return __real_calloc(count, size);
}

void *ps_calloc(size_t count, size_t size)
{
    assert(!locked && count == fw::wx::rainCapacity && size == sizeof(fw::wx::RainEntry));
    ++psramAttempts;
    return nullptr; // Exercise the internal-RAM fallback.
}

bool pkgTxPush(const char *text, size_t length, int delay, uint8_t channels, const DigiKey *key)
{
    assert(!locked && length && length == std::strlen(text) && length < sizeof(payload));
    assert(!delay && !key);
    std::memcpy(payload, text, length + 1);
    route = channels;
    ++pushes;
    return false; // Recognition has always been independent of queue acceptance.
}

int main()
{
    constexpr auto stream = "prefix MQTT:2026-12-21,08:30,1.5,12.5,123,405,101.25,23.75,88,4.1,5.2,-145.5,93,14.25";
    WeatherData raw{};
    raw.visable = WX_PM25;
    assert(!fw::wx::parseCsv(nullptr, raw));
    assert(!fw::wx::parseCsv("plain sensor input", raw));
    assert(raw.visable == WX_PM25);
    assert(fw::wx::parseCsv(stream, raw));
    assert(!edits && !pushes && !internalAttempts && !psramAttempts);
    assert(raw.rain == 1.5F && raw.windspeed == 12.5F && raw.winddirection == 123);
    assert(raw.solar == 405 && raw.barometric == 1012.5F);
    assert(raw.temperature == 23.75F && raw.humidity == 88 && raw.windgust == 14.25F);
    assert(raw.vbat == 4.1F && raw.vsolar == 5.2F && raw.ibat == -145.5F && raw.pbat == 93);
    assert((raw.visable & (WX_PM25 | WX_RAIN | WX_TEMP)) == (WX_PM25 | WX_RAIN | WX_TEMP));
    assert(fw::wx::parseCsv("MQTT:date,time,2.5,,90", raw));
    assert(raw.rain == 2.5F && raw.winddirection == 90 && !raw.windspeed && !raw.windgust);

    config.wx_2rf = config.wx_2inet = true;
    uint8_t expected = RF_CHANNEL | INET_CHANNEL;
#ifdef RF2
    config.wx_2rf2 = true;
    expected |= RF2_CHANNEL;
#endif
    assert(!getCSV2Wx(String("plain")));
    assert(!pushes && !edits);
    assert(getCSV2Wx(String(stream)));
    assert(edits == 1 && pushes == 1 && route == expected && config.wx_flage == UINT32_MAX);
    assert(std::strcmp(payload, ".../...g...t...r...p...P...h..b.....") == 0);
    assert(weather.rain == 1.5F && !weather.visable && internalAttempts == 1);
    assert(weather.rain24hr == 0 && weather.rainmidnight == 0);
    refuseStorage = false;
    config.wx_sensor_enable[4] = true;
    config.wx_sensor_ch[4] = 1;
    sen[0].visable = true;
    sen[0].sample = 5.5;
    sen[0].average = 3.125;
    assert(getCSV2Wx(String(stream)));
    assert(pushes == 2 && std::strstr(payload, "r021p...P..."));
    assert(weather.rain24hr == 4 && weather.rainmidnight == 4);
    char buffer[500];
    assert(getRawWx(buffer, sizeof(buffer)) && internalAttempts == 2);
#ifdef BOARD_HAS_PSRAM
    assert(psramAttempts == 2);
#else
    assert(!psramAttempts);
#endif
    assert(getWxJson(buffer, sizeof(buffer), false));
    assert(std::strcmp(buffer, "{\"timeStamp\":\"1700000000\"}") == 0);
    assert(!getRawWx(nullptr, 0));
    char small[] = "guard";
    assert(!getRawWx(small, 1) && small[0] == 0 && small[1] == 'u');
    assert(!getWxJson(small, 1, true) && small[0] == 0 && small[1] == 'u');
    assert(internalAttempts == 2 && !locked && !getWxJson(nullptr, 0, false));

    float f = 0;
    uint16_t u16 = 0;
    uint32_t u32 = 0;
    getSensor(WX_RAIN, &f, 4, true);
    assert(f == 5.5F && (weather.visable & WX_RAIN));
    sen[0].timeAvg = 10;
    getSensor(WX_RAIN, &f, 4, true);
    getSensor(WX_RAIN, &u16, 4, true);
    getSensor(WX_RAIN, &u32, 4, false);
    assert(f == 3.125F && u16 == 3 && u32 == 5);
    config.wx_sensor_ch[4] = SENSOR_NUMBER + 1;
    getSensor(WX_RAIN, &f, 4, false);
    assert(f == 3.125F && !(weather.visable & WX_RAIN));
}
