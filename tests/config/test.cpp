#include "config.h"
#include "LITTLEFS.h"
#include <ArduinoJson.h>
#include <utility>
fs::LITTLEFSFS LITTLEFS;

static constexpr const char *primary = "/default.cfg";
static constexpr const char *backup = "/last.cfg";
static constexpr const char *stage = "/last.tmp";

static Configuration makeRevision(bool newer)
{
    Configuration value{};
    value.rf_freq_offset = newer ? -456 : 123;
    value.igate_timestamp = !newer;
    value.uart2_enable = !newer;
    value.ppp_flow_ctrl = newer ? 1 : 2;
    value.pwr_sleep_interval = newer ? 600 : 60;
    value.wifi_sta[0].enable = !newer;
    strcpy(value.wifi_sta[0].wifi_ssid, newer ? "B" : "Revision-A-First-Network");
    strcpy(value.wifi_sta[4].wifi_ssid, newer ? "" : "Revision-A-Last-Network");
    strcpy(value.tlm0_PARM[12], newer ? "New" : "OldParam");
    strcpy(value.host_name, newer ? "B" : "revision-a-host");
    value.msg_retry = newer ? 5 : 3;
    return value;
}

static void assertRevision(const Configuration &actual, const Configuration &expected)
{
    assert(actual.rf_freq_offset == expected.rf_freq_offset);
    assert(actual.igate_timestamp == expected.igate_timestamp);
    assert(actual.uart2_enable == (expected.uart2_enable && SOC_UART_NUM > 2));
    assert(actual.ppp_flow_ctrl == expected.ppp_flow_ctrl);
    assert(actual.pwr_sleep_interval == expected.pwr_sleep_interval);
    assert(actual.wifi_sta[0].enable == expected.wifi_sta[0].enable);
    assert(strcmp(actual.wifi_sta[0].wifi_ssid, expected.wifi_sta[0].wifi_ssid) == 0);
    assert(strcmp(actual.wifi_sta[4].wifi_ssid, expected.wifi_sta[4].wifi_ssid) == 0);
    assert(strcmp(actual.tlm0_PARM[12], expected.tlm0_PARM[12]) == 0);
    assert(strcmp(actual.host_name, expected.host_name) == 0);
    assert(actual.msg_retry == expected.msg_retry);
}

static void assertStoredRevision(const char *path, const Configuration &expected)
{
    Configuration loaded{};
    assert(loadConfiguration(path, loaded));
    assertRevision(loaded, expected);
}

// Keep the persisted files and discard all transient filesystem fault settings.
static void rebootFilesystem()
{
    auto persisted = std::move(LITTLEFS.files);
    LITTLEFS = {};
    LITTLEFS.files = std::move(persisted);
}

static void assertPublished(const std::string &expected)
{
    assert(LITTLEFS.files.at(primary) == expected);
    assert(LITTLEFS.files.at(backup) == expected);
    assert(!LITTLEFS.exists(stage));
}

static std::string testSequentialRevisions(const Configuration &first, const Configuration &second)
{
    LITTLEFS = {};
    Configuration in = first;
    Configuration out{};
    assert(saveConfiguration(primary, in));
    const auto firstBytes = LITTLEFS.files.at(primary);
    assertPublished(firstBytes);
    assert(loadConfiguration(primary, out));
    assertRevision(out, first);

    in = second;
    assertPublished(firstBytes);
    assert(saveConfiguration(primary, in));
    const auto secondBytes = LITTLEFS.files.at(primary);
    assert(firstBytes != secondBytes);
    assertPublished(secondBytes);
    assert(loadConfiguration(primary, out));
    assertRevision(out, second);

    rebootFilesystem();
    assertStoredRevision(primary, second);
    assertStoredRevision(backup, second);
    return secondBytes;
}

static void testFailedPublish(const Configuration &first, const Configuration &second)
{
    LITTLEFS = {};
    assert(saveConfiguration(primary, first));
    const auto previous = LITTLEFS.files;

    LITTLEFS.limitedPath = stage;
    LITTLEFS.limit = 32;
    assert(!saveConfiguration(primary, second));
    assert(LITTLEFS.files == previous);

    LITTLEFS.limit = std::string::npos;
    LITTLEFS.corruptOnFlush = stage;
    assert(!saveConfiguration(primary, second));
    assert(LITTLEFS.files == previous);

    LITTLEFS.corruptOnFlush.clear();
    LITTLEFS.failRename = true;
    assert(!saveConfiguration(primary, second));
    assert(LITTLEFS.files == previous);

    rebootFilesystem();
    assertStoredRevision(primary, first);
    assertStoredRevision(backup, first);
    assert(LITTLEFS.files == previous);
}

static void testFailedPrimaryUpdate(const Configuration &first, const Configuration &second,
                                    const std::string &secondBytes)
{
    LITTLEFS = {};
    assert(saveConfiguration(primary, first));
    const auto firstBytes = LITTLEFS.files.at(primary);

    // The backup has already been published when opening the primary fails.
    LITTLEFS.failWriteOpen = primary;
    assert(!saveConfiguration(primary, second));
    assert(LITTLEFS.files.at(backup) == secondBytes);
    assert(LITTLEFS.files.at(primary) == firstBytes);
    assert(!LITTLEFS.exists(stage));

    rebootFilesystem();
    // A valid primary currently takes precedence over the newer backup.
    assertStoredRevision(primary, first);
    assertStoredRevision(backup, second);

    // A short write damages the primary without changing the published backup.
    assert(saveConfiguration(primary, first));
    assertPublished(firstBytes);
    LITTLEFS.limitedPath = primary;
    LITTLEFS.limit = 32;
    assert(!saveConfiguration(primary, second));
    assert(LITTLEFS.files.at(backup) == secondBytes);
    assert(LITTLEFS.files.at(primary).size() == 32);
    assert(!LITTLEFS.exists(stage));

    rebootFilesystem();
    assertStoredRevision(primary, second);
    assertPublished(secondBytes);

    // All bytes were written, but verification detects the invalid final brace.
    assert(saveConfiguration(primary, first));
    LITTLEFS.corruptOnFlush = primary;
    assert(!saveConfiguration(primary, second));
    assert(LITTLEFS.files.at(backup) == secondBytes);
    assert(LITTLEFS.files.at(primary).size() == secondBytes.size());
    assert(LITTLEFS.files.at(primary).back() == '!');
    assert(!LITTLEFS.exists(stage));

    rebootFilesystem();
    assertStoredRevision(primary, second);
    assertPublished(secondBytes);
}

static void testLegacyAndRecovery()
{
    LITTLEFS = {};
    Configuration in{}, out{};
    in.igate_timestamp = in.uart2_enable = true;
    in.ppp_flow_ctrl = 2;
    auto &files = LITTLEFS.files;
    assert(saveConfiguration(primary, in));
    assert(loadConfiguration(primary, out));
    assert(out.igate_timestamp && out.ppp_flow_ctrl == 2);
    assert(out.uart2_enable == (SOC_UART_NUM > 2));
    const auto good = files.at(backup);
    assert(good == files.at(primary));
    JsonDocument doc;
    assert(!deserializeJson(doc, good));
    doc.remove("pppFlow");
    doc.remove("ntpHost");
    doc["pppFlowCtrl"] = 1;
    serializeJson(doc, files[primary]);
    assert(loadConfiguration(primary, out) && out.ppp_flow_ctrl == 1);
    doc["pppFlow"] = 0;
    serializeJson(doc, files[primary]);
    assert(loadConfiguration(primary, out) && out.ppp_flow_ctrl == 0);

    // Simulate a failed repair followed by another short write.
    files.erase(primary);
    LITTLEFS.limit = 32;
    assert(loadConfiguration(primary, out) && out.ppp_flow_ctrl == 2);
    assert(files.at(backup) == good);
    in.igate_timestamp = false;
    assert(!saveConfiguration(primary, in));
    assert(files.at(backup) == good);
    LITTLEFS.limit = std::string::npos;
    LITTLEFS.failRename = true;
    assert(!saveConfiguration(primary, in));
    assert(files.at(backup) == good);
    LITTLEFS.failRename = false;
    assert(loadConfiguration(primary, out) && out.igate_timestamp);
    assert(files.at(primary) == good);
    assert(saveConfiguration(primary, in));
    assert(loadConfiguration(primary, out) && !out.igate_timestamp);
}

int main()
{
    testLegacyAndRecovery();
    const auto first = makeRevision(false);
    const auto second = makeRevision(true);
    const auto secondBytes = testSequentialRevisions(first, second);
    testFailedPublish(first, second);
    testFailedPrimaryUpdate(first, second, secondBytes);
    printf("Configuration recovery and revision tests passed, SOC_UART_NUM=%d\n", SOC_UART_NUM);
}
