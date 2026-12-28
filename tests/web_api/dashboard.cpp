// What the dashboard shows of the device, from small stand-ins of its parts.
#include "api_dashboard.h"
#include "app/statistics.h"
#include "aprs/history.h"
#include "board/battery_state.h"
#include "board/tsens.h"
#include "rx_load.h"
#include "config.h"
#include "config_files.h"
#include "network/wifi.h"
#include "sensors/fan.h"
#include "storage/flash_gate.h"
#include <LITTLEFS.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <cassert>
#include <string>

statusType status{};
static int64_t startedUs = 3000000;
int64_t esp_timer_get_time() { return startedUs; }
static fw::board::BatterySnapshot battery{};
fw::board::BatterySnapshot fw::board::batterySnapshot() { return battery; }
static bool warm = false;
bool fw::board::readChipTemperature(float &celsius, TemperatureUse)
{
    if (warm)
        celsius = 41.26F;
    return warm;
}
#ifdef T_BEAM_S3_1W
fw::sensor::FanSnapshot fw::sensor::fanSnapshot() { return {38.5F, 40, true}; }
#define FAN "\"fan_temperature\":38.5,\"fan\":40,"
#else
#define FAN ""
#endif
uint8_t wifiModeEffective() { return 3; }
uint32_t packetHistoryVersion() { return 77; }
// A format holds the file system. Then nobody may ask it for its room.
unsigned long FilesMock::usedBytes() const { return assert(!fw::storage::flashFormats()), 65536; }
unsigned long FilesMock::totalBytes() const { return assert(!fw::storage::flashFormats()), 131072; }
void fw::web::registerStationApi(AsyncWebServer &) {} // tests/web_stations has it
static fw::radio::RxLoadReading loads[2]{{0, true, 0}, {0, true, 0}};
fw::radio::RxLoadReading APRS_rxLoad(uint8_t channel) { return loads[channel - 1]; }

static bool has(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

void testDashboard(std::string (*get)(const std::string &path))
{
    const RadioConfig before = config.rf;
    config.rf = {};
    config.rf.en = true;
    config.rf.type = RF_SX1262;
    config.rf.mode = 1;
    config.rf.freq = 433.775F;
    config.rf.bw = 125;
    config.rf.br = 9.6F;
    config.rf.sf = 12;
    config.rf.cr = 5;
    config.rf.power = 22;
    config.rf.pa = 10;
    config.rf.max_power = 30;
    config.rf.lna_ext = 16;
    config.rf.rx_boost = true;
    config.timeZone = 5.5F;
    config.aprs_port = 14580;
    std::memset(config.igate_mycall, 'C', sizeof(config.igate_mycall)); // without an end
    config.igate_ssid = 15;
    std::strcpy(config.digi_mycall, "N0CALL"); // no "-0"
    config.digi_ssid = 0;
    config.digi_delay = 300;
    config.trk_mycall[0] = '\0'; // no "-9" alone
    config.trk_ssid = 9;
    std::strcpy(config.trk_item, "CAR");
    config.trk_smartbeacon = true;
    config.trk_interval = 60;
    std::strcpy(config.wx_mycall, "N0CALL");
    config.wx_ssid = 13;
    config.wx_object[0] = '\0';
    std::memset(config.igate_host, 'h', sizeof(config.igate_host)); // without an end
    std::string text = get("/api/v1/dashboard");
    assert(has(text, "{\"uptime\":3,\"ram\":100500,\"ram_size\":300000,\"psram\":7000000,\"psram_size\":8000000,\"files\":65536,\"files_size\":131072,"
                     "\"cpu\":240,\"cpu_temperature\":null," FAN "\"time_zone\":5.5,"
                     "\"igate_call\":\"CCCCCCCCCC-15\",\"digi_call\":\"N0CALL\",\"digi_delay\":300,\"tracker_call\":\"\",\"tracker_object\":\"CAR\",\"tracker_smart\":true,"
                     "\"tracker_interval\":60,\"wx_call\":\"N0CALL-13\",\"wx_object\":\"\",\"wifi\":3,\"bluetooth\":false,"));
    // Longer than millis() can count.
    startedUs = int64_t(50) * 86400 * 1000000;
    assert(has(get("/api/v1/dashboard"), "{\"uptime\":4320000,"));
    startedUs = 3000000;
    // The curve of the board counts, and else the gain that the user has entered.
#if defined(RF2)
    const char *const output = "\"pa\":\"unknown\",\"output\":30.0,\"output_estimate\":true", *const without = "null";
#elif defined(T_BEAM_S3_1W)
    const char *const output = "\"pa\":\"fitted\",\"output\":33.0,\"output_estimate\":true", *const without = "null";
#else
    const char *const output = "\"pa\":\"none\",\"output\":30.0,\"output_estimate\":true", *const without = "-10.0";
#endif
    assert(has(text, "\"radios\":[{\"on\":true,\"mode\":1,\"frequency\":433.775,\"bandwidth\":125,\"sf\":12,\"cr\":5,\"bitrate\":9.6,\"power\":22,"));
    assert(has(text, output));
#ifdef RF2
    assert(has(text, "\"gain\":18},{\"on\":false,"));
#else
    assert(has(text, "\"gain\":18}]}"));
#endif
    {
        const auto format = fw::storage::FlashClaim::take();
        assert(has(get("/api/v1/dashboard"), "\"files\":null,\"files_size\":null,"));
    }
    battery = {3.987F, true};
    warm = config.igate_en = true;
    config.rf.pa = 0;
    config.rf.power = -10; // below the curve
    config.rf.type = RF_SX1276; // without a boosted receiver
    text = get("/api/v1/dashboard");
    assert(!has(text, "battery_percent"));
    assert(has(text, "\"battery\":3.99,\"cpu\":240,\"cpu_temperature\":41.3,") && has(text, "\"server\":\"hhhhhhhhhhhhhhhhhhhh\",\"port\":14580,"));
    assert(has(text, "\"power\":-10,\"pa\":") && has(text, ("\"output\":" + std::string(without) + ",\"output_estimate\":false,\"gain\":16}").c_str()));
    battery = {3.987F, true, 76};
    assert(has(get("/api/v1/dashboard"), "\"battery\":3.99,\"battery_percent\":76,\"cpu\":240,"));
    battery = {3.987F, false, 76}; // The newest try has failed.
    assert(!has(get("/api/v1/dashboard"), "battery"));
    config.igate_en = false;

    status.rxCount = 1;
    status.allCount = 2;
    status.txCount = 3;
    status.rf2inet = 4;
    status.inet2rf = 5;
    status.inet2rfNotHeard = 8;
    status.inet2rfOwn = 9;
    status.inet2rfRepeated = 10;
    status.digiCount = 6;
    status.dropCount = 7;
    status.errorCount = 4294967295;
    assert(get("/api/v1/statistics") == "{\"radio_rx\":1,\"packet_rx\":2,\"packet_tx\":3,\"rf2inet\":4,\"inet2rf\":5,\"inet2rf_own\":9,\"inet2rf_not_heard\":8,\"inet2rf_repeated\":10,\"digi\":6,\"drop\":7,\"error\":4294967295,"
                                        "\"wifi_rssi\":null,\"heard\":77,"
                                        "\"radios\":[{\"rx_airtime\":0,\"crc_errors\":0}"
#ifdef RF2
                                        ",{\"rx_airtime\":0,\"crc_errors\":0}"
#endif
                                        "]}");
    // The airtime of a radio that cannot tell it is null, never 0.
    loads[0] = {90500, true, 3};
    loads[1] = {0, false, 1};
    assert(has(get("/api/v1/statistics"), "\"radios\":[{\"rx_airtime\":90500,\"crc_errors\":3}"));
#ifdef RF2
    assert(has(get("/api/v1/statistics"), ",{\"rx_airtime\":null,\"crc_errors\":1}]}"));
#endif
    loads[0] = loads[1] = {UINT32_MAX, true, UINT32_MAX};
    WiFi.up = true;
    assert(has(get("/api/v1/statistics"), "\"wifi_rssi\":-61,"));

    // The longest answers.
    status.rxCount = status.allCount = status.txCount = status.rf2inet = status.inet2rf = UINT32_MAX;
    status.inet2rfOwn = status.inet2rfNotHeard = status.inet2rfRepeated = UINT32_MAX;
    status.digiCount = status.dropCount = status.errorCount = UINT32_MAX;
    assert(has(get("/api/v1/statistics"), "\"error\":4294967295,") && has(get("/api/v1/statistics"), "\"heard\":"));
    std::memset(config.igate_host, 1, sizeof(config.igate_host));
    std::memset(config.bt_name, 1, sizeof(config.bt_name));
    for (char *const text : {config.igate_mycall, config.digi_mycall, config.trk_mycall, config.wx_mycall, config.trk_item, config.wx_object})
        std::memset(text, 1, 10);
    config.igate_ssid = config.digi_ssid = config.trk_ssid = config.wx_ssid = 255;
    config.digi_delay = config.trk_interval = 65535;
    config.igate_en = true;
    config.rf.freq = config.rf.bw = config.rf.br = config.timeZone = -1.17549435e-38F;
    config.rf.power = config.rf.pa = config.rf.lna_ext = -128;
#ifdef RF2
    config.rf1 = config.rf;
#endif
    get("/api/v1/dashboard");
    config.igate_en = false;
    std::memset(config.igate_host, 0, sizeof(config.igate_host));
    std::memset(config.bt_name, 0, sizeof(config.bt_name));
    for (char *const text : {config.igate_mycall, config.digi_mycall, config.trk_mycall, config.wx_mycall, config.trk_item, config.wx_object})
        std::memset(text, 0, 10);
    config.rf = before;
}
