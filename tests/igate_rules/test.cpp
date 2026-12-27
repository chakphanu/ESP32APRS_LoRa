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
    const auto judge = [&](const char *info) { return judgeMessage(info, {}, heard, 60); };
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
    status.inet2rf = status.inet2rfOwn = status.inet2rfNotHeard = status.inet2rfRepeated = 0;
    assert(!send(message) && status.inet2rfNotHeard == 1);
    noteHeard(packet("HS5XYZ", 10, {}, "}HS1ABC-7>APRS,TCPIP,HS5XYZ-10*:>hello"), 1);
    noteHeard(packet("HS1ABC", 7, {"TCPIP"}), 1);
    assert(!send(message) && status.inet2rfNotHeard == 2);
    // The message goes out on RF1. 0 is a packet that no radio has received.
    for (uint8_t radio : {0, 2})
        noteHeard(packet("HS1ABC", 7), radio);
    assert(!send(message) && status.inet2rfNotHeard == 3);
    noteHeard(packet("HS1ABC", 7, {"WIDE1"}), 1);
    assert(send(message) && sent.back() == "HS5TQA-12>APE32L,RFONLY:}K1ABC-3>APRS,TCPIP,HS5TQA-12*::HS1ABC-7 :hello");
    pass(1800);
    assert(send("K1ABC-3>APRS,qAC,SERVER::HS1ABC-7 :ack5"));
    pass(1);
    assert(!send("K1ABC-3>APRS,qAC,SERVER::HS1ABC-7 :rej5") && status.inet2rfNotHeard == 4);
    // The rule is for messages. The filter decides on the rest, as on bulletins.
    assert(send("K1ABC-3>APRS::BLN1     :Meeting") && send("K1ABC-3>APRS:>status") && send("K1ABC-3>APRS::K1ABC-3  :PARM.Volt"));
    config.inet2rfFilter = FILTER_TELEMETRY;
    assert(!send("K1ABC-3>APRS::HS5TQA-9 :UNIT 3 ready{42"));
    assert(!send("K1ABC-3>APRS::HS9FAR   :UNIT 3 ready{43"));
    assert(send("K1ABC-3>APRS::K1ABC-3  :UNIT.Volt"));
    config.inet2rfFilter = FILTER_POSITION;
    assert(!send("K1ABC-3>APRS::BLN1     :Other") && !send(message) && status.inet2rfNotHeard == 4);
    config.inet2rfFilter = 0xffff;

    noteHeard(packet("HS1ABC", 7), 1);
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
    assert(!send("K1ABC-3>APRS,NOGATE,qAC,SERVER::HS1ABC-7 :no") && status.inet2rfNotHeard == 4);
    queueFull = true;
    assert(!send("K1ABC-3>APRS::HS1ABC-7 :full"));
    queueFull = false;
    assert(send("K1ABC-3>APRS::HS1ABC-7 :full"));
    // A sender with letters in its SSID goes by the same rules.
    assert(send("WHO-IS>APJIW4,TCPIP*,qAC,AE5PL-JF::HS1ABC-7 :Thailand") &&
           sent.back() == "HS5TQA-12>APE32L,RFONLY:}WHO-IS>APJIW4,TCPIP,HS5TQA-12*::HS1ABC-7 :Thailand");
    assert(!send("WHO-IS>APJIW4,TCPIP*,qAC,AE5PL-JF::HS1ABC-8 :Thailand") && status.inet2rfNotHeard == 5);
}

// A message for this device stays off RF, whoever was heard with its call.
static void testOwnCalls()
{
    OwnCalls own;
    own.add("HS5TQA", 12);
    own.add("HS5TQA-9");
    own.add("");
    own.add("HS5TQA-150");
    own.add("HS", 1);
    assert(own.count == 2 && own.has("hs5tqa-9") && own.has("HS5TQA-12") && !own.has("HS5TQA") && !own.has(""));
    for (int i = 0; i < 9; ++i)
        own.add("HS5TQB", i);
    assert(own.count == OwnCalls::capacity);
    HeardStations heard;
    heard.add("HS5TQA-9", 0);
    assert(judgeMessage(":HS5TQA-9 :ack1", own, heard, 1) == Downlink::OwnCall);
    assert(judgeMessage(":BLN1     :hello", own, heard, 1) == Downlink::Send);

    status.inet2rf = status.inet2rfOwn = status.inet2rfNotHeard = status.inet2rfRepeated = 0;
    const auto to = [](const char *call) {
        char line[64];
        snprintf(line, sizeof(line), "K1ABC-3>APRS::%-9s:hello", call);
        return send(line);
    };
    for (uint8_t ssid : {0, 3, 7, 9, 12, 13})
        noteHeard(packet("HS5TQA", ssid), 1); // Through a digipeater, or another device of the owner.
    assert(!to("HS5TQA-9") && !to("HS5TQA-12") && status.inet2rfOwn == 2 && status.inet2rfNotHeard == 0);
    // Only what is switched on belongs to this device.
    for (const char *call : {"HS5TQA", "HS5TQA-3", "HS5TQA-7", "HS5TQA-13"})
        assert(to(call));
    config.digi_en = config.trk_en = config.wx_en = config.tlm0_en = true;
    for (const char *call : {"HS5TQA", "HS5TQA-3", "HS5TQA-7", "HS5TQA-13"})
        assert(!to(call));
    assert(status.inet2rfOwn == 6);
    config.msg_enable = config.digi_en = config.trk_en = config.wx_en = config.tlm0_en = false;
    assert(to("HS5TQA-9"));
    config.msg_enable = true;
}

static void testRepeats()
{
    const auto key = [](const std::string &line) { return SentLines::keyOf(line); };
    const uint64_t first = key("K1ABC-3>APRS,TCPIP*,qAC,ONE:>hello, all: of you");
    assert(first && first == key("K1ABC-3>APRS,WIDE1-1*,qAR,N1TEST:>hello, all: of you") && first == key("K1ABC-3>APRS:>hello, all: of you"));
    for (const char *other : {"K1ABC-3>APRS:>hello, all: of yoU", "K1ABC>APRS:>hello, all: of you", "K1ABC-3>APRX:>hello, all: of you",
                              "K1ABC-3>APRS:>hello, all: of you ", "K1ABC-3>APRS:", "K1ABC-3>APRS", ""})
        assert(key(other) && key(other) != first);
    SentLines lines;
    assert(!lines.has(first, 0));
    lines.add(first, 5);
    assert(lines.has(first, 35) && !lines.has(first, 36));
    for (unsigned i = 0; i < SentLines::capacity; ++i)
        lines.add(1000 + i, 6);
    assert(!lines.has(first, 6));
    lines.add(first, 7);
    unsigned kept = 0;
    for (unsigned i = 0; i < SentLines::capacity; ++i)
        kept += lines.has(1000 + i, 7);
    assert(lines.has(first, 7) && kept == SentLines::capacity - 1);

    status.inet2rf = status.inet2rfOwn = status.inet2rfNotHeard = status.inet2rfRepeated = 0;
    pass(100);
    noteHeard(packet("HS1ABC", 7), 1);
    assert(send("K1ABC-3>APRS,TCPIP*,qAC,ONE::HS1ABC-7 :again{4"));
    pass(11);
    assert(!send("K1ABC-3>APRS,TCPIP*,qAC,TWO::HS1ABC-7 :again{4") && status.inet2rfRepeated == 1);
    assert(send("K1ABC-3>APRS,TCPIP*,qAC,TWO::HS1ABC-7 :again{5"));
    pass(19);
    // A line that was held back does not make the wait longer.
    assert(!send("K1ABC-3>APRS::HS1ABC-7 :again{4") && status.inet2rfRepeated == 2);
    pass(1);
    assert(send("K1ABC-3>APRS::HS1ABC-7 :again{4"));
    // Every type of packet, and only what has got into the queue.
    assert(send("K1ABC-3>APRS:>status") && !send("K1ABC-3>APRS:>status") && status.inet2rfRepeated == 3);
    queueFull = true;
    assert(!send("K1ABC-3>APRS:>full"));
    queueFull = false;
    assert(send("K1ABC-3>APRS:>full") && status.inet2rfRepeated == 3);
    // Each line has one reason.
    assert(!send("K1ABC-3>APRS::HS5TQA-9 :own") && !send("K1ABC-3>APRS::HS5TQA-9 :own"));
    assert(!send("K1ABC-3>APRS::HS9FAR   :far") && !send("K1ABC-3>APRS::HS9FAR   :far"));
    assert(status.inet2rfOwn == 2 && status.inet2rfNotHeard == 2 && status.inet2rfRepeated == 3);
}

int main()
{
    testHeardStations();
    testAddressee();
    testGate();
    testOwnCalls();
    testRepeats();
    printf("Rules from APRS-IS to RF passed, %zu stations in %zu bytes\n", HeardStations::capacity, sizeof(HeardStations));
}
