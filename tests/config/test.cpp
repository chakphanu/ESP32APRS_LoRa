#include "config.h"
#include "LITTLEFS.h"
#include <ArduinoJson.h>
#include <utility>

using fw::CommandMode;
fs::LITTLEFSFS LITTLEFS;

static constexpr const char *primary = "/default.cfg";
static constexpr const char *backup = "/last.cfg";
static constexpr const char *stage = "/last.tmp";

// With the keys that every settings file has.
static std::string settingsWith(std::string text)
{
    const std::string rest = text.substr(text.find('{') + 1);
    return "{\"WiFiMode\":1,\"rfMode\":1,\"igateMycall\":\"\"" + std::string(rest.front() == '}' ? "" : ",") + rest;
}

static Configuration makeRevision(bool newer)
{
    Configuration value{};
    value.rf.freq_offset = newer ? -456 : 123;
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
    assert(actual.rf.freq_offset == expected.rf.freq_offset);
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

static void assertBufferedStageWrites(size_t size)
{
    std::vector<size_t> expected(size / 256, 256);
    if (size % 256)
        expected.push_back(size % 256);
    const auto &actual = LITTLEFS.writeSizes.at(stage);
    fprintf(stderr, "Stage write calls for %zu bytes: %zu (expected %zu)\n",
            size, actual.size(), expected.size());
    assert(actual == expected);
}

static void testBufferedStageWrites(const Configuration &first, const Configuration &second)
{
    LITTLEFS = {};
    assert(saveConfiguration(primary, second));
    const size_t originalSize = LITTLEFS.files.at(primary).size();

    // Pad ordinary string fields so the serialized JSON ends on a block boundary.
    Configuration aligned = second;
    const size_t padding = (256 - originalSize % 256) % 256;
    size_t remaining = padding;
    for (auto &network : aligned.wifi_sta)
    {
        const size_t count = std::min(remaining, sizeof(network.wifi_pass) - 1);
        memset(network.wifi_pass, 'x', count);
        network.wifi_pass[count] = '\0';
        remaining -= count;
    }
    assert(remaining == 0);
    assert(saveConfiguration(primary, aligned));
    const size_t alignedSize = originalSize + padding;
    assert(LITTLEFS.files.at(primary).size() == alignedSize);
    assertPublished(LITTLEFS.files.at(primary));
    assertBufferedStageWrites(alignedSize);

    Configuration withTail = aligned;
    strcpy(withTail.ntp_host, "ntp.net");
    const size_t tailSize = alignedSize + 7;
    assert(saveConfiguration(primary, withTail));
    assert(LITTLEFS.files.at(primary).size() == tailSize);
    assertPublished(LITTLEFS.files.at(primary));
    assertBufferedStageWrites(tailSize);
    Configuration loaded{};
    assert(loadConfiguration(primary, loaded));
    assertRevision(loaded, withTail);
    assert(strcmp(loaded.ntp_host, "ntp.net") == 0);
    for (size_t i = 0; i < 5; ++i)
        assert(strcmp(loaded.wifi_sta[i].wifi_pass, aligned.wifi_sta[i].wifi_pass) == 0);

    // A short write must not publish, and must stop subsequent block writes.
    assert(saveConfiguration(primary, first));
    const auto previous = LITTLEFS.files;
    LITTLEFS.limitedPath = stage;
    LITTLEFS.limit = 256 + 17;
    assert(!saveConfiguration(primary, withTail));
    assert(LITTLEFS.files == previous);
    assert((LITTLEFS.writeSizes.at(stage) == std::vector<size_t>{256, 256}));

    // A short final full block must also prevent publication.
    LITTLEFS.limit = alignedSize - 1;
    assert(!saveConfiguration(primary, aligned));
    assert(LITTLEFS.files == previous);
    assertBufferedStageWrites(alignedSize);

    // A short final partial block is only visible when the buffer is drained.
    LITTLEFS.limit = tailSize - 1;
    assert(!saveConfiguration(primary, withTail));
    assert(LITTLEFS.files == previous);
    assertBufferedStageWrites(tailSize);

    rebootFilesystem();
    assertStoredRevision(primary, first);
    assertStoredRevision(backup, first);
    assert(saveConfiguration(primary, second));
    assertBufferedStageWrites(originalSize);
}

// The copy for the start fails after last.cfg has the new settings. What a save answers has
// to be what the next start does: it tells the user, and a trial of signed commands ends by it.
static void testFailedPrimaryUpdate(const Configuration &first, const Configuration &second,
                                    const std::string &secondBytes)
{
    enum Fault { NotOpened, Full, Corrupt };
    for (const Fault fault : {NotOpened, Full, Corrupt})
        for (const bool removable : {true, false})
        {
            LITTLEFS = {};
            assert(saveConfiguration(primary, first));
            const auto firstBytes = LITTLEFS.files.at(primary);
            if (fault == NotOpened)
                LITTLEFS.failWriteOpen = primary;
            if (fault == Full)
            {
                LITTLEFS.limitedPath = primary;
                LITTLEFS.limit = 32;
            }
            if (fault == Corrupt)
                LITTLEFS.corruptOnFlush = primary;
            LITTLEFS.failRemove = !removable;
            const bool saved = saveConfiguration(primary, second);
            assert(saved == (removable || fault != NotOpened));
            assert(LITTLEFS.files.at(backup) == secondBytes && !LITTLEFS.exists(stage));
            assert(LITTLEFS.exists(primary) == !removable);

            rebootFilesystem();
            assertStoredRevision(primary, saved ? second : first);
            assert(LITTLEFS.files.at(backup) == secondBytes);
            assert(LITTLEFS.files.at(primary) == (saved ? secondBytes : firstBytes));
        }

    for (bool openFailure : {false, true})
    {
        LITTLEFS = {};
        assert(saveConfiguration(primary, first));
        LITTLEFS.failWriteOpen = primary;
        LITTLEFS.failRemove = true;
        if (openFailure)
            LITTLEFS.failReadOpen = primary;
        else
            LITTLEFS.readable[primary] = 8;
        Configuration next = second;
        next.keep_absent_keys = true;
        assert(!saveConfiguration(primary, next));
        rebootFilesystem();
        assertStoredRevision(primary, first);
        assertStoredRevision(backup, first);
    }
    // The RAM settings may not require absent keys. Reach the final
    // verification with both the write and the primary read unavailable.
    LITTLEFS = {};
    assert(saveConfiguration(primary, first));
    LITTLEFS.failReadOpen = LITTLEFS.failWriteOpen = primary;
    LITTLEFS.failRemove = true;
    assert(!saveConfiguration(primary, second));
    rebootFilesystem();
    assertStoredRevision(primary, first);

    LITTLEFS = {};
    LITTLEFS.failWriteOpen = primary;
    assert(saveConfiguration(primary, second));
    rebootFilesystem();
    assertStoredRevision(primary, second);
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

// The old key was on by default, so its value is not a choice the owner made.
static void testMessageCommandsStayOff()
{
    LITTLEFS = {};
    Configuration in{}, out{};
    std::string &file = LITTLEFS.files[primary];
    for (const CommandMode mode : {CommandMode::Off, CommandMode::Signed, CommandMode::Insecure})
    {
        in.message_commands = mode;
        out.message_commands = mode == CommandMode::Off ? CommandMode::Insecure : CommandMode::Off;
        assert(saveConfiguration(primary, in));
        assert(loadConfiguration(primary, out) && out.message_commands == mode);
    }

    // Files of other versions, and damaged ones. Nothing but its own word gives Insecure.
    const std::pair<const char *, CommandMode> files[] = {
        {"{}", CommandMode::Off},
        {"{\"cmdOnMsg\":true}", CommandMode::Off},
        {"{\"cmdOnMsg\":true,\"cmdOnMsgSigned\":false}", CommandMode::Off},
        {"{\"cmdOnMsg\":true,\"cmdOnMsgSigned\":true}", CommandMode::Signed},
        {"{\"cmdOnMsgSigned\":true}", CommandMode::Signed},
        {"{\"cmdOnMsgSigned\":true,\"cmdByMessage\":\"off\"}", CommandMode::Off},
        {"{\"cmdOnMsgSigned\":true,\"cmdByMessage\":\"other\"}", CommandMode::Off},
        {"{\"cmdByMessage\":\"insecure\"}", CommandMode::Insecure},
        {"{\"cmdByMessage\":\"Insecure\"}", CommandMode::Off},
        {"{\"cmdByMessage\":\"insecure \"}", CommandMode::Off},
        {"{\"cmdByMessage\":\"\"}", CommandMode::Off},
        {"{\"cmdByMessage\":2}", CommandMode::Off},
        {"{\"cmdByMessage\":true}", CommandMode::Off},
        {"{\"cmdByMessage\":[\"insecure\"]}", CommandMode::Off},
    };
    for (const auto &[text, mode] : files)
    {
        file = settingsWith(text);
        out.message_commands = CommandMode::Insecure;
        assert(loadConfiguration(primary, out) && out.message_commands == mode);
    }

    // Saving what was loaded drops the old keys. Older firmware reads the file as off.
    assert(saveConfiguration(primary, out));
    JsonDocument doc;
    assert(!deserializeJson(doc, file));
    assert(doc["cmdOnMsg"].isNull() && doc["cmdOnMsgSigned"].isNull() && doc["cmdByMessage"] == "off");
}

// A backup, also one of this device, keeps everything but this mode.
static void testBackupSwitchesOff()
{
    LITTLEFS = {};
    Configuration in{}, out{};
    in.message_commands = CommandMode::Signed;
    in.at_cmd_mqtt = true;
    std::strcpy(in.msg_mycall, "N0CALL-7");
    assert(saveConfiguration(primary, in));
    std::string &file = LITTLEFS.files.at(primary);
    const std::string saved = file;
    bool wasOn = false;
    assert(switchOffMessageCommands(primary, wasOn) == FileCheck::Good && wasOn && file.size() == saved.size() - 3);
    assert(loadConfiguration(primary, out) && out.message_commands == CommandMode::Off && out.at_cmd_mqtt && !std::strcmp(out.msg_mycall, "N0CALL-7"));
    const std::string off = file;
    assert(switchOffMessageCommands(primary, wasOn) == FileCheck::Good && !wasOn && file == off);
    // Other ways to write the same.
    for (const char *on : {"{ \"cmdOnMsgSigned\" : 1 }", "{\"cmdOnMsgSi\\u0067ned\":true}", "{\"cmdOnMsgSigned\":false,\"cmdOnMsgSigned\":true}",
                           "{\"cmdByMessage\":\"insecure\"}", "{\"cmdByMessage\":\"off\",\"cmdByMessage\":\"insecure\"}",
                           "{\"cmdOnMsgSigned\":true,\"cmdByMessage\":\"signed\"}", "{\"cmdOnMsgSigned\":true,\"cmdByMessage\":null}"})
    {
        file = settingsWith(on);
        assert(switchOffMessageCommands(primary, wasOn) == FileCheck::Good && wasOn);
        assert(loadConfiguration(primary, out) && out.message_commands == CommandMode::Off);
    }
    file = "{\"cmdOnMsgSigned\":true"; // loadConfiguration() refuses it too.
    assert(switchOffMessageCommands(primary, wasOn) == FileCheck::NotSettings && !wasOn && file.back() == 'e');
    assert(switchOffMessageCommands("/none.cfg", wasOn) == FileCheck::Failed);
    file = saved;
    LITTLEFS.limit = 100;
    assert(switchOffMessageCommands(primary, wasOn) == FileCheck::Failed);
    LITTLEFS = {};
}

// Any other JSON would load as a device without a login, and the next save would write
// it over the good copy.
static void testOtherJson()
{
    const Configuration good = makeRevision(true);
    for (const char *other : {"{}", "[]", "null", "5", "\"text\"", "true", "{\"a\":1}", "[{\"WiFiMode\":1}]", "", "no JSON",
                              "{\"WiFiMode\":1,\"rfMode\":1}", "{\"WiFiMode\":1,\"igateMycall\":\"\"}", "{\"rfMode\":1,\"igateMycall\":\"\"}"})
    {
        LITTLEFS = {};
        assert(saveConfiguration(primary, good));
        const std::string saved = LITTLEFS.files.at(backup);
        LITTLEFS.files[primary] = other;
        bool wasOn = true;
        assert(switchOffMessageCommands(primary, wasOn) == FileCheck::NotSettings && !wasOn && LITTLEFS.files.at(primary) == other);
        Configuration out{};
        assert(loadConfiguration(primary, out));
        assertRevision(out, good);
        assertPublished(saved);
        // Without a good copy the live settings stay.
        LITTLEFS.files = {{primary, other}, {backup, other}};
        const Configuration live = out;
        assert(!loadConfiguration(primary, out) && !memcmp(&out, &live, sizeof(out)));
    }
}

// Lets the memory for a document run out.
extern "C" void *__libc_malloc(size_t);
extern "C" void *__libc_realloc(void *, size_t);
static size_t largest = SIZE_MAX;
extern "C" void *malloc(size_t size) { return size > largest ? nullptr : __libc_malloc(size); }
extern "C" void *realloc(void *old, size_t size) { return size > largest ? nullptr : __libc_realloc(old, size); }

static constexpr const char *broken = "/broken.cfg";

// Which start must not end in a factory reset, and what is kept for a repair by hand.
static void testUnusableFiles()
{
    LITTLEFS = {};
    assert(saveConfiguration(primary, makeRevision(true)));
    const std::string good = LITTLEFS.files.at(primary);
    const std::string half = good.substr(0, good.size() / 2), zeros(good.size(), '\0');
    Configuration out = makeRevision(false);
    const Configuration live = out;
    using Files = std::map<std::string, std::string>;
    const auto start = [&](const Files &files, size_t memory = SIZE_MAX) {
        LITTLEFS.files = files;
        out = live;
        largest = memory; // Only now: the files of the test need some too.
        const LoadResult result = loadConfiguration(primary, out);
        largest = SIZE_MAX;
        assert(result || !memcmp(&out, &live, sizeof(out)));
        return result;
    };
    const auto mayReset = [](const LoadResult &result) { return !result.loaded && !result.mustKeep; };
    const auto keep = [](const LoadResult &result) { return !result.loaded && result.mustKeep; };

    LITTLEFS = {};
    // A new device, and one with two damaged files: the longer one is kept, in place of an older one.
    assert(mayReset(start({})) && LITTLEFS.files.empty());
    assert(mayReset(start({{primary, ""}, {backup, ""}})) && !LITTLEFS.exists(broken));
    assert(mayReset(start({{primary, half}})) && LITTLEFS.files == (Files{{broken, half}}));
    assert(mayReset(start({{backup, half}})) && LITTLEFS.files == (Files{{broken, half}}));
    assert(mayReset(start({{primary, half}, {backup, "{}"}, {broken, "old"}})) && LITTLEFS.files == (Files{{broken, half}, {backup, "{}"}}));
    assert(mayReset(start({{primary, "{}"}, {backup, half}})) && LITTLEFS.files == (Files{{broken, half}, {primary, "{}"}}));
    assert(mayReset(start({{primary, zeros}})) && LITTLEFS.files == (Files{{broken, zeros}}));
    // Nothing is lost with a good copy.
    for (const std::string &other : {std::string(), half, zeros, std::string("{}")})
        assert(start({{primary, other}, {backup, good}}) && LITTLEFS.files == (Files{{primary, good}, {backup, good}}));

    // No memory for one of them: both stay, and the older copy does not come back either.
    const Files both{{primary, good}, {backup, good}}, second{{primary, half}, {backup, good}};
    for (const Files &files : {both, second})
    {
        assert(keep(start(files, 500)) && LITTLEFS.files == files);
        assert(start(files));
    }
    // An uploaded primary may be newer than the backup. A read failure
    // must leave it available for a later boot, even with a usable backup.
    assert(saveConfiguration(primary, live));
    const Files different{{primary, good}, {backup, LITTLEFS.files.at(backup)}};
    const auto checkFallback = [&] {
        const LoadResult result = start(different);
        assert(result && result.mustKeep && LITTLEFS.files == different);
        assertRevision(out, live);
        rebootFilesystem();
        const LoadResult retry = loadConfiguration(primary, out);
        assert(retry && !retry.mustKeep && LITTLEFS.files == different);
        assertRevision(out, makeRevision(true));
    };
    LITTLEFS.transientRead = primary;
    checkFallback();
    LITTLEFS.failStat = primary;
    assert(keep(start({})) && LITTLEFS.files.empty());
    LITTLEFS = {};
    for (const size_t from : {size_t{0}, size_t{100}, good.size() - 1})
    {
        LITTLEFS.readable = {{primary, from}, {backup, from}};
        assert(keep(start(both)) && LITTLEFS.files == both);
        LITTLEFS.readable = {{primary, from}};
        checkFallback();
        LITTLEFS.readable = {{primary, from}};
        for (const Files &files : {Files{{primary, good}}, Files{{primary, good}, {backup, half}}})
            assert(keep(start(files)) && LITTLEFS.files == files);
        LITTLEFS.readable = {{backup, from}};
        assert(keep(start(second)) && LITTLEFS.files == second);
    }
    LITTLEFS = {};
    LITTLEFS.failReadOpen = primary;
    assert(keep(start({{primary, good}})));
    checkFallback();
    LITTLEFS = {};
}

// A save and a load give every number back with the same bits, also twice. The text of
// EQNS on the air depends on them, also on the sign of zero.
static void testNumbersKeepTheirBits()
{
    const float values[] = {0, -0.0F, 1, -1, 0.0001F, -0.0001F, 0.00001F, 0.000012345678F, 0.333333333F, -10.123F,
                            100.50177F, 161.975F, 999999.5F, 1000000, -1000000, 16777216};
    for (const float value : values)
    {
        LITTLEFS = {};
        Configuration config{};
        float *const numbers[] = {&config.wx_lat, &config.tlm0_EQNS[0][0], &config.tlm0_EQNS[4][2], &config.igate_tlm_factor[4],
                                  &config.digi_tlm_offset[0], &config.trk_tlm_EQNS[2][1], &config.sensor[9].eqns[2]};
        for (float *number : numbers)
            *number = value;
        for (int turn = 0; turn < 2; ++turn)
        {
            assert(saveConfiguration(primary, config));
            Configuration loaded{};
            assert(loadConfiguration(primary, loaded));
            float *const back[] = {&loaded.wx_lat, &loaded.tlm0_EQNS[0][0], &loaded.tlm0_EQNS[4][2], &loaded.igate_tlm_factor[4],
                                   &loaded.digi_tlm_offset[0], &loaded.trk_tlm_EQNS[2][1], &loaded.sensor[9].eqns[2]};
            for (float *number : back)
                assert(!std::memcmp(number, &value, sizeof(value)));
            config = loaded;
        }
    }
}

int main()
{
    testNumbersKeepTheirBits();
    testUnusableFiles();
    testOtherJson();
    testMessageCommandsStayOff();
    testBackupSwitchesOff();
    testLegacyAndRecovery();
    const auto first = makeRevision(false);
    const auto second = makeRevision(true);
    const auto secondBytes = testSequentialRevisions(first, second);
    testFailedPublish(first, second);
    testBufferedStageWrites(first, second);
    testFailedPrimaryUpdate(first, second, secondBytes);
    printf("Configuration recovery and revision tests passed, SOC_UART_NUM=%d\n", SOC_UART_NUM);
}
