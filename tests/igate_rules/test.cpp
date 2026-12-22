// What goes from APRS-IS to RF: the rules alone, then with the settings, the clock and the queue.
#include "aprs/downlink.h"
#include "aprs/downlink_rules.h"
#include "app/statistics.h"
#include "aprs/packet_type.h"
#include "aprs/tx.h"
#include "config.h"
#include <esp_timer.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace fw::aprs;

Configuration config;
statusType status;
static int64_t nowUs = 5000000;
int64_t esp_timer_get_time() { return nowUs; }
static void pass(int64_t seconds) { nowUs += seconds * 1000000; }

static bool queueFull = false;
static std::vector<std::string> sent;
bool pkgTxPush(const char *info, size_t len, int dly, uint8_t channel, const DigiKey *digi)
{
    assert(!dly && !digi && channel == RF_CHANNEL && info[len] == 0);
    if (!queueFull)
        sent.emplace_back(info, len);
    return !queueFull;
}

static AX25Msg packet(const char *call, uint8_t ssid = 0, std::vector<const char *> path = {}, const char *info = ">On air")
{
    AX25Msg msg{};
    strcpy(msg.src.call, call);
    msg.src.ssid = ssid;
    strcpy(msg.dst.call, "APRS");
    for (const char *hop : path)
        strcpy(msg.rpt_list[msg.rpt_count++].call, hop);
    msg.len = strlen(info);
    memcpy(msg.info, info, msg.len);
    return msg;
}

static void testHeardStations()
{
    char call[10];
    assert(heardStation(packet("HS1ABC", 7), call) == "HS1ABC-7");
    assert(heardStation(packet("HS1ABC", 0, {"RELAY", "WIDE1"}), call) == "HS1ABC");
    // Only the station that made a third-party packet was on the air.
    assert(heardStation(packet("HS5XYZ", 10, {}, "}HS1ABC-7>APRS,TCPIP,HS5XYZ-10*:>hello"), call) == "HS5XYZ-10");
    for (const char *hop : {"TCPIP", "TCPXX", "tcpip"})
    {
        assert(heardStation(packet("HS1ABC", 7, {"WIDE1", hop}), call).empty());
        assert(heardStation(packet(hop), call).empty());
    }

    HeardStations heard;
    assert(!heard.has("HS1ABC", 0) && !heard.has("", 0));
    heard.add("", 0);
    heard.add("HS1ABC-7", 10);
    assert(!heard.has("", 10) && heard.has("HS1ABC-7", 10) && heard.has("hs1abc-7", 1810) && !heard.has("HS1ABC-7", 1811));
    for (const char *other : {"HS1ABC", "HS1ABC-70", "HS1ABC-8", "HS1ABC-"})
        assert(!heard.has(other, 10));
    heard.add("HS1ABC-7", 1800);
    assert(heard.has("HS1ABC-7", 3600) && !heard.has("HS1ABC-7", 3601));

    // A full table loses the station heard longest ago, and nobody has two places.
    const auto name = [](unsigned i) { return "E2" + std::to_string(1000 + i); };
    const unsigned size = HeardStations::capacity;
    HeardStations full;
    for (unsigned round = 0; round < 3; ++round)
        for (unsigned i = 0; i < size; ++i)
            full.add(name(i), 100 * round + i);
    full.add(name(0), 400);
    full.add(name(size), 401);
    for (unsigned i = 0; i <= size; ++i)
        assert(full.has(name(i), 500) == (i != 1));
}

static void testAddressee()
{
    assert(addresseeOf(":HS1ABC-7 :hello{12") == "HS1ABC-7" && addresseeOf(":HS1ABC-15:ack12") == "HS1ABC-15");
    assert(addresseeOf(":HS1ABC   ::") == "HS1ABC" && addresseeOf(":HS1ABC   :") == "HS1ABC");
    for (const char *info : {"", ":", ":HS1ABC-7:hello", ">HS1ABC-7 :hello", ":HS1ABC-7  :hello", ":HS1ABC-7 ", ":         :hello"})
        assert(addresseeOf(info).empty());

    HeardStations heard;
    heard.add("HS1ABC-7", 0);
    const auto judge = [&](const char *info) { return judgeMessage(info, heard, 60); };
    for (const char *info : {":HS1ABC-7 :hello", ":HS1ABC-7 :hello{1}", ":HS1ABC-7 :ack1", ":HS1ABC-7 :rej1", ":HS1ABC-7 :?APRSP",
                             ":BLN1     :Meeting", ":BLNA     :Net", ":BLN4WX   :Rain", ":NWS-WARN :Storm"})
        assert(judge(info) == Downlink::Send);
    for (const char *info : {":HS1ABC   :hello", ":HS1ABC-8 :ack1", ":HS1ABC-8 :rej1", ":ALL      :hello", ":HS1ABC-7:hello", ":"})
        assert(judge(info) == Downlink::NotHeard);
}

static bool send(const std::string &line)
{
    char text[300];
    assert(line.size() < sizeof(text));
    memcpy(text, line.c_str(), line.size() + 1);
    const size_t before = sent.size();
    const uint32_t counted = status.inet2rf;
    const bool done = sendDownlink(text, line.size(), pkgType(strchr(line.c_str(), ':') + 1));
    assert(sent.size() == before + done && status.inet2rf == counted + done);
    return done;
}

static void testGate()
{
    const std::string message = "K1ABC-3>APRS,TCPIP*,qAC,SERVER::HS1ABC-7 :hello";
    status = {};
    assert(!send(message) && status.inet2rfNotHeard == 1);
    noteHeard(packet("HS5XYZ", 10, {}, "}HS1ABC-7>APRS,TCPIP,HS5XYZ-10*:>hello"));
    noteHeard(packet("HS1ABC", 7, {"TCPIP"}));
    assert(!send(message) && status.inet2rfNotHeard == 2);
    noteHeard(packet("HS1ABC", 7, {"WIDE1"}));
    assert(send(message) && sent.back() == "HS5TQA-12>APE32L,RFONLY:}K1ABC-3>APRS,TCPIP,HS5TQA-12*::HS1ABC-7 :hello");
    pass(1800);
    assert(send("K1ABC-3>APRS,qAC,SERVER::HS1ABC-7 :ack5"));
    pass(1);
    assert(!send("K1ABC-3>APRS,qAC,SERVER::HS1ABC-7 :rej5") && status.inet2rfNotHeard == 3);
    // The rule is for messages. The filter decides on the rest, as on bulletins.
    assert(send("K1ABC-3>APRS::BLN1     :Meeting") && send("K1ABC-3>APRS:>status") && send("K1ABC-3>APRS::K1ABC-3  :PARM.Volt"));
    config.inet2rfFilter = FILTER_POSITION;
    assert(!send("K1ABC-3>APRS::BLN1     :Other") && !send(message) && status.inet2rfNotHeard == 3);
    config.inet2rfFilter = 0xffff;

    noteHeard(packet("HS1ABC", 7));
    for (uint8_t mode : {RF_MODE_OFF, RF_MODE_AIS})
    {
        config.rf.mode = mode;
        assert(!send(message));
    }
    config.rf = {};
    config.rf.en = false;
    assert(!send(message));
    config.rf = {};
    config.inet2rf = false;
    assert(!send(message));
    config.inet2rf = true;
    assert(!send("K1ABC-3>APRS,NOGATE,qAC,SERVER::HS1ABC-7 :no") && status.inet2rfNotHeard == 3);
    queueFull = true;
    assert(!send("K1ABC-3>APRS::HS1ABC-7 :full"));
    queueFull = false;
    assert(send("K1ABC-3>APRS::HS1ABC-7 :full"));
}

int main()
{
    testHeardStations();
    testAddressee();
    testGate();
    printf("Rules from APRS-IS to RF passed, %zu stations in %zu bytes\n", HeardStations::capacity, sizeof(HeardStations));
}
