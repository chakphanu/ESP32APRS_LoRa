// A firmware without a feature keeps what the settings file holds for it.
//
//   full write FILE          a file with every feature in use
//   reduced resave IN OUT    loads it, changes one setting and saves
//   full check IN OUT        OUT is IN with only that change
#include "config.h"
#include "LITTLEFS.h"
#include "config_paths.h"
#include "core/features.h"
#include "json_fields.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

fs::LITTLEFSFS LITTLEFS;
using fw::config_paths::primaryFile;

static std::string readHost(const char *path)
{
    FILE *file = fopen(path, "rb");
    assert(file);
    std::string text;
    for (int c; (c = fgetc(file)) != EOF;)
        text += static_cast<char>(c);
    fclose(file);
    return text;
}

static void writeHost(const char *path, const std::string &text)
{
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(text.data(), 1, text.size(), file) == text.size());
    fclose(file);
}

static std::unique_ptr<Configuration> loaded(const std::string &text)
{
    LITTLEFS = {};
    LITTLEFS.files[primaryFile] = text;
    std::unique_ptr<Configuration> config(new Configuration{});
    assert(loadConfiguration(primaryFile, *config) && config->keep_absent_keys);
    return config;
}

#ifdef RF2
template <size_t N> static void fill(char (&text)[N], char letter)
{
    memset(text, letter, N - 1);
    text[N - 1] = 0;
}

static void write(const char *path)
{
    const std::unique_ptr<Configuration> out(new Configuration{});
    Configuration &c = *out;
    c.pwr_sleep_interval = 600;
    c.rf1.en = true, c.rf1.freq = 433.775f, c.rf1.freq_offset = -1234, c.rf1.bw = 125, c.rf1.br = 4.8f;
    c.rf1.power = 3, c.rf1.max_power = 22, c.rf1.lna_ext = 5, c.rf1.nss_gpio = 7, c.rf1.dio1_gpio = -1;
    c.igate_loc2rf2 = c.digi_loc2rf2 = c.msg_rf2 = true;
    c.en_mqtt = true, c.mqtt_port = 8883, c.mqtt_topic_flag = 3, c.mqtt_subscribe_flag = 1;
    fill(c.mqtt_host, 'h'), fill(c.mqtt_topic, 't'), fill(c.mqtt_subscribe, 's');
    fill(c.mqtt_user, 'u'), fill(c.mqtt_pass, 'p');
    c.en_syslog = true, c.syslog_port = 1514, c.syslog_level = 0;
    fill(c.syslog_server, 'l');
    c.ppp_enable = true, c.ppp_serial = 1, c.ppp_serial_baudrate = 921600, c.ppp_tx_gpio = 17, c.ppp_rx_gpio = 18;
    fill(c.ppp_apn, 'a'), fill(c.ppp_pin, '7');
    c.bt_slave = true, c.bt_mode = 2, c.bt_power = 9;
    fill(c.bt_name, 'n'), fill(c.bt_uuid, 'i'), fill(c.bt_uuid_rx, 'r'), fill(c.bt_uuid_tx, 'x');
    // A driver that a product leaves out, on both controllers, and a port that nobody knows.
    const uint8_t ports[] = {PORT_CCS811_I2C0, PORT_CCS811_I2C1, PORT_PZEM, PORT_MCP342x_I2C0, SENSOR_PORT_NUM};
    for (size_t i = 0; i < sizeof(ports); ++i)
    {
        c.sensor[i].enable = true, c.sensor[i].port = ports[i], c.sensor[i].address = 0x5A;
        c.sensor[i].samplerate = 60, c.sensor[i].eqns[1] = 1.5f;
    }
    c.log = LOG_IGATE | LOG_FLASH;
    c.oled_enable = true, c.oled_timeout = 45, c.disp_brightness = 77;
    assert(saveConfiguration(primaryFile, c));
    writeHost(path, LITTLEFS.files.at(primaryFile));
}

static void check(const char *in, const char *out)
{
    const auto before = loaded(readHost(in)), after = loaded(readHost(out));
    assert(after->en_mqtt && after->mqtt_port == 8883 && strlen(after->mqtt_user) == sizeof(after->mqtt_user) - 1);
    assert(after->en_syslog && after->syslog_port == 1514 && after->syslog_level == 0);
    assert(strlen(after->syslog_server) == sizeof(after->syslog_server) - 1);
    assert(after->rf1.en && after->rf1.freq == 433.775f && after->rf1.br == 4.8f && after->rf1.freq_offset == -1234);
    assert(after->ppp_enable && after->ppp_tx_gpio == 17 && !strcmp(after->ppp_pin, before->ppp_pin));
    assert(!strcmp(after->bt_uuid, before->bt_uuid) && after->bt_mode == 2);
    assert(after->sensor[0].port == PORT_CCS811_I2C0 && after->sensor[4].port == SENSOR_PORT_NUM);
    assert(after->sensor[1].enable && after->sensor[1].address == 0x5A);
    assert(after->log == (LOG_IGATE | LOG_FLASH) && after->disp_brightness == 77);
    before->timeZone = 5.5f;
    JsonDocument wanted, got;
    fw::settings::toJson(*before, wanted);
    fw::settings::toJson(*after, got);
    std::string one, other;
    serializeJson(wanted, one);
    serializeJson(got, other);
    assert(one == other);
}
#else
static void failedReads(const std::string &initial)
{
    using fw::config_paths::backupFile;
    const auto config = loaded(initial);
    config->timeZone = 5.5f;
    const auto refused = [&] {
        const auto files = LITTLEFS.files;
        assert(!saveConfiguration(primaryFile, *config));
        assert(LITTLEFS.files == files && LITTLEFS.writeSizes.empty());
    };

    LITTLEFS.readable[primaryFile] = 8;
    refused();
    LITTLEFS.files[backupFile] = initial;
    // Read errors do not justify taking an older revision of omitted fields.
    JsonDocument older;
    assert(!deserializeJson(older, initial));
    older["mqttPort"] = 1883;
    std::string previous;
    serializeJson(older, previous);
    LITTLEFS.files[backupFile] = previous;
    refused();
    LITTLEFS.readable.clear();
    LITTLEFS.transientRead = primaryFile;
    refused();
    LITTLEFS.failReadOpen = primaryFile;
    refused();

    LITTLEFS.files[backupFile] = initial;
    LITTLEFS.readable[primaryFile] = 8;
    LITTLEFS.failReadOpen = backupFile;
    refused();
    LITTLEFS.failReadOpen.clear();
    LITTLEFS.files[backupFile] = "{}";
    refused();
    LITTLEFS.readable.clear();
    LITTLEFS.files.clear();
    refused();

    // Reject unrelated JSON and recover from the backup. The identifying fields
    // must still come from the current settings, not from the backup.
    LITTLEFS.files[primaryFile] = "{}";
    LITTLEFS.files[backupFile] = initial;
    config->wifi_mode = 2;
    assert(saveConfiguration(primaryFile, *config));
    JsonDocument saved;
    assert(!deserializeJson(saved, LITTLEFS.files.at(primaryFile)));
    assert(saved["WiFiMode"] == 2 && saved["rf1Freq"].as<float>() == 433.775f);
}

static void resave(const char *in, const char *out)
{
    const std::string initial = readHost(in);
    failedReads(initial);
    const auto config = loaded(initial);
    // Kept in the file, not taken into use.
    assert(!config->en_syslog && !config->syslog_server[0]);
    assert(!config->en_mqtt && !config->mqtt_host[0] && !config->ppp_enable && !config->bt_slave && !config->rf1.en);
    JsonDocument doc;
    fw::settings::toJson(*config, doc);
    assert(doc["mqttHost"].isNull() && doc["syslogHost"].isNull() && doc["pppAPN"].isNull() && doc["rf1Freq"].isNull() && doc["btName"].isNull());
    config->timeZone = 5.5f;
    assert(saveConfiguration(primaryFile, *config));
    writeHost(out, LITTLEFS.files.at(primaryFile));
    // From the copy, when the file itself is damaged.
    LITTLEFS.files[primaryFile] = "{";
    assert(saveConfiguration(primaryFile, *config) && LITTLEFS.files.at(primaryFile) == readHost(out));
    // Factory settings keep nothing of the old ones, and no password.
    const std::unique_ptr<Configuration> fresh(new Configuration{});
    assert(saveConfiguration(primaryFile, *fresh));
    JsonDocument clean;
    assert(!deserializeJson(clean, LITTLEFS.files.at(primaryFile)));
    assert(clean["mqttPass"].isNull() && clean["pppPin"].isNull() && clean["btPin"].isNull() && clean["rf1Freq"].isNull());
}
#endif

int main(int argc, char **argv)
{
    assert(argc > 2);
#ifdef RF2
    if (!strcmp(argv[1], "write"))
        write(argv[2]);
    else
        check(argv[2], argv[3]);
#else
    resave(argv[2], argv[3]);
#endif
}
