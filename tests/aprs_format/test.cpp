// Lines built by the position, status, message and IGate formatters over a
// reproducible corpus. Without arguments it prints the first cases of every
// kind and one hash per group; with a group count it prints every line.
#include "main.h"
#include "adapter.h"
#include "igate.h"
#include "message.h"
#include "network/aprs_is.h"
#include "aprs/beacon.h"
#include <parse_aprs.h>
#include <cassert>
#include <string>

Configuration config;
double LastLat, LastLng;
time_t lastTimeStamp;
std::atomic<uint16_t> SB_SPEED{0};
statusType status;
extern msgType *msgQueue;
extern uint16_t msgID;
static msgType messageRows[PKGLISTSIZE];

static time_t nowSec;
static size_t allocations;
static std::string out;

extern "C" {
time_t __wrap_time(time_t *value)
{
    if (value)
        *value = nowSec;
    return nowSec;
}
void *__real_malloc(size_t);
void *__real_realloc(void *, size_t);
void *__real_calloc(size_t, size_t);
void *__wrap_malloc(size_t n) { ++allocations; return __real_malloc(n); }
void *__wrap_realloc(void *p, size_t n) { ++allocations; return __real_realloc(p, n); }
void *__wrap_calloc(size_t n, size_t s) { ++allocations; return __real_calloc(n, s); }
char *utoa(unsigned n, char *s, int) { sprintf(s, "%u", n); return s; }
char *itoa(int n, char *s, int) { sprintf(s, "%d", n); return s; }
}

uint32_t millis() { return 1000; }

static void print(const char *label, const char *text, size_t length)
{
    out += label;
    for (size_t i = 0; i < length; ++i)
    {
        const unsigned char c = text[i];
        char hex[5];
        if (c >= 0x20 && c < 0x7f && c != '\\')
            out += char(c);
        else
        {
            snprintf(hex, sizeof(hex), "\\%02x", c);
            out += hex;
        }
    }
    out += '\n';
}

static bool queueFull;
bool pkgTxPush(const char *info, size_t length, int delay, uint8_t channel, const DigiKey *digi)
{
    // The contract of the real queue.
    if (length >= sizeof(txQueueType::Info))
    {
        ++status.dropCount;
        return false;
    }
    if (!info || !memchr(info, '>', length) || !channel || queueFull)
        return false;
    assert(!delay && !digi);
    char label[16];
    snprintf(label, sizeof(label), "tx %u ", channel);
    print(label, info, length);
    return true;
}
bool pkgTxPushHeard(const char *info, size_t length) { return pkgTxPush(info, length, 0, INET_CHANNEL, nullptr); }
AprsIsState aprsIsState() { return AprsIsState::Verified; }

// The table of the messages, if the last step has changed it.
static void printChat()
{
    static uint32_t seen = messageHistoryVersion();
    if (seen == messageHistoryVersion())
        return;
    seen = messageHistoryVersion();
    MessageHistorySnapshot rows;
    if (snapshotMessages(rows))
        for (size_t i = 0; i < rows.count; ++i)
        {
            char label[80];
            snprintf(label, sizeof(label), "row %d %d %u %.10s ", rows.rows[i].ack, rows.rows[i].rxtx,
                     rows.rows[i].msgID, rows.rows[i].callsign);
            print(label, rows.rows[i].text, strlen(rows.rows[i].text));
        }
}

struct Random
{
    uint64_t state;
    uint32_t next()
    {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return state >> 16;
    }
    uint32_t below(uint32_t n) { return next() % n; }
    bool one(uint32_t n) { return !below(n); }
    double between(double low, double high) { return low + (high - low) * (next() / 4294967296.0); }
};
static Random rnd;

template <size_t N>
static void text(char (&field)[N], size_t longest, const char *letters)
{
    const size_t length = rnd.below(longest + 1);
    memset(field, 0, N);
    for (size_t i = 0; i < length; ++i)
        field[i] = letters[rnd.below(strlen(letters))];
}

static const char callLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
static const char printable[] = " !\"#$%&'()*+,-./0123456789:;<=>?@AZ[\\]^_`az{|}~\xe0\xb8\x81";

static void symbol(char (&field)[3])
{
    static const char tables[] = "/\\/\\/\\0AZ9";
    field[0] = tables[rnd.below(sizeof(tables) - 1)];
    field[1] = char('!' + rnd.below(94));
    field[2] = 0;
    if (rnd.one(40))
        field[rnd.below(2)] = 0; // A configuration file can leave it empty.
}

static uint8_t pathIndex() { return rnd.below(19); }
static uint8_t ssid() { return rnd.one(20) ? rnd.below(256) : rnd.below(16); }

static void randomConfig()
{
    config = {};
    nowSec = 1600000000 + rnd.below(200000000);
    for (auto &path : config.path)
        text(path, rnd.one(4) ? sizeof(path) - 1 : 20, "WIDE12-,ABC*");
    text(config.trk_mycall, 9, callLetters);
    text(config.igate_mycall, rnd.one(4) ? 9 : 6, callLetters);
    text(config.digi_mycall, 9, callLetters);
    text(config.msg_mycall, 9, callLetters);
    config.trk_ssid = ssid();
    config.igate_ssid = ssid();
    config.digi_ssid = ssid();
    config.trk_path = pathIndex();
    config.igate_path = pathIndex();
    config.digi_path = pathIndex();
    config.msg_path = pathIndex();
    text(config.trk_comment, sizeof(config.trk_comment) - 1, printable);
    text(config.igate_comment, sizeof(config.igate_comment) - 1, printable);
    text(config.digi_comment, sizeof(config.digi_comment) - 1, printable);
    text(config.trk_item, 9, printable);
    text(config.igate_object, 9, printable);
    text(config.trk_status, sizeof(config.trk_status) - 1, printable);
    text(config.igate_status, sizeof(config.igate_status) - 1, printable);
    text(config.digi_status, sizeof(config.digi_status) - 1, printable);
    text(config.igate_phg, sizeof(config.igate_phg) - 1, "PHG0123456789");
    text(config.digi_phg, sizeof(config.digi_phg) - 1, "PHG0123456789");
    symbol(config.trk_symbol);
    symbol(config.trk_symmove);
    symbol(config.trk_symstop);
    symbol(config.igate_symbol);
    symbol(config.digi_symbol);
    config.trk_timestamp = rnd.one(3);
    config.igate_timestamp = rnd.one(2);
    config.digi_timestamp = rnd.one(2);
    config.trk_compress = rnd.one(2);
    config.trk_altitude = rnd.one(2);
    config.trk_smartbeacon = rnd.one(2);
    config.trk_lspeed = 5;
    config.trk_mice_type = rnd.below(9);
    config.rf.power = rnd.below(3) * 10;
    for (bool *flag : {&config.trk_loc2rf, &config.trk_loc2inet, &config.trk_loc2rf2, &config.igate_loc2rf,
                       &config.igate_loc2inet, &config.igate_loc2rf2, &config.digi_loc2rf,
                       &config.digi_loc2inet, &config.digi_loc2rf2, &config.msg_rf, &config.msg_inet,
                       &config.msg_rf2})
        *flag = rnd.below(3);
    config.rf.en = !rnd.one(4);
    config.rf.mode = rnd.below(6);
    config.inet2rf = rnd.below(3);
    config.inet2rfFilter = rnd.next();
    config.msg_enable = !rnd.one(10);
    config.msg_encrypt = rnd.one(2);
    config.msg_retry = rnd.below(4);
    config.msg_interval = 30;
    for (int i = 0; i < 32; ++i)
        config.msg_key[i] = "0123456789abcdefABCDEF"[rnd.below(22)];
}

static double latitude()
{
    static const double edges[] = {0, 90, -90, 13.7333333, -0.00001, 9.99999, 59.999999, 45.99999};
    return rnd.one(8) ? edges[rnd.below(8)] : rnd.between(-90, 90);
}

static double longitude()
{
    static const double edges[] = {0, 180, -180, 100.5, -0.00001, 9.99999, 99.999999, 109.99999};
    return rnd.one(8) ? edges[rnd.below(8)] : rnd.between(-180, 180);
}

static double altitude()
{
    return rnd.one(5) ? 0 : rnd.one(5) ? rnd.between(-400, 0) : rnd.between(0, rnd.one(4) ? 40000 : 900);
}

// What the scheduler adds between the position and the comment.
static const char *extra()
{
    static const char *const texts[] = {"", "", "|!!!!|", "|!\"#$%&'()*+,|", " ?RSSI ?SNR ?FREQ",
                                        "|!!!!!!!!!!!!| ?RSSI ?SNR ?FREQ"};
    return texts[rnd.below(6)];
}

static void trackerState()
{
    char state[120];
    snprintf(state, sizeof(state), "last %.9f %.9f %lld %u\n", LastLat, LastLng, (long long)lastTimeStamp, unsigned(SB_SPEED.load()));
    out += state;
}

static void trackerCase()
{
    randomConfig();
    fw::position::PositionData fix{};
    fix.source = fw::position::Source::Gnss;
    fix.valid = !rnd.one(10);
    fix.latitude = latitude();
    fix.longitude = longitude();
    fix.altitudeCm = std::floor(altitude() * 100);
    fix.altitudeValid = !rnd.one(5);
    fix.speedCentiKnots = rnd.one(4) ? 0 : rnd.below(rnd.one(4) ? 99999 : 9000);
    fix.courseDeg = rnd.one(6) ? 0 : rnd.one(8) ? 360 : rnd.below(36000) / 100.0;
    fix.quality.satellites = rnd.below(12);
    fix.qualityValid = !rnd.one(5);
    fix.motionValid = !rnd.one(5);
    SB_SPEED = rnd.below(12);
    LastLat = LastLng = 0;
    if (!rnd.one(3))
    {
        LastLat = fix.latitude + rnd.between(-0.02, 0.02);
        LastLng = fix.longitude + rnd.between(-0.02, 0.02);
    }
    lastTimeStamp = rnd.one(4) ? 0 : nowSec - time_t(rnd.below(400));
    const String line = rnd.one(4) ? fixedTrackerLine(extra()) : trackerLine(fix, extra());
    print("line ", line.c_str(), line.length());
    trackerState();
}

static void fixedCase()
{
    randomConfig();
    config.trk_lat = latitude();
    config.trk_lon = longitude();
    config.trk_alt = altitude();
    altitude(); // Keeps the sequence of the recorded cases.
    const String line = fixedTrackerLine(extra());
    print("line ", line.c_str(), line.length());
}

static void stationCase()
{
    randomConfig();
    const String line = rnd.one(2) ? igateLine(latitude(), longitude(), altitude(), extra())
                                   : digiLine(latitude(), longitude(), altitude(), extra());
    print("line ", line.c_str(), line.length());
}

static void statusCase()
{
    randomConfig();
    tracker_status(config.trk_status);
    igate_status(config.igate_status);
    digi_status(config.digi_status);
}

static std::string words(size_t longest)
{
    std::string text;
    for (size_t left = rnd.below(longest + 1); left; --left)
        text += printable[rnd.below(sizeof(printable) - 1)];
    return text;
}

static void drops(uint32_t before)
{
    if (status.dropCount != before)
        out += "drop " + std::to_string(status.dropCount - before) + "\n";
}

static void messageCase()
{
    static const time_t started = 1700000000;
    randomConfig();
    nowSec = started + time_t(msgID) * 7;
    const uint32_t before = status.dropCount;
    char call[13];
    text(call, 12, callLetters);
    if (rnd.one(2))
        strcpy(call, "HS5TQA-1");
    switch (rnd.below(6))
    {
    case 0:
    case 1:
        sendAPRSMessage(call, words(rnd.one(3) ? 255 : 67).c_str(), config.msg_encrypt);
        break;
    case 2:
        nowSec += 100000;
        sendAPRSMessageRetry();
        break;
    default:
    {
        if (rnd.one(3))
            text(config.msg_mycall, 9, callLetters);
        else
            strcpy(config.msg_mycall, "W1AW");
        std::string body = rnd.one(5) ? "ack" + std::to_string(rnd.below(msgID + 2)) : words(67);
        if (config.msg_encrypt && !rnd.one(5))
        {
            // The sender derives its key stream from its own call and number.
            Configuration kept = config;
            strcpy(config.msg_mycall, "HS5TQA-1");
            config.msg_encrypt = false;
            uint8_t key[16];
            for (int i = 0; i < 16; ++i)
                key[i] = uint8_t(std::stoi(std::string(config.msg_key + 2 * i, 2), nullptr, 16));
            const uint16_t id = rnd.below(65536);
            body = encrypted(body.c_str(), key, id).c_str();
            config = kept;
            body += "{" + std::to_string(id);
        }
        else if (!rnd.one(4))
            body += "{" + (rnd.one(8) ? words(6) : std::to_string(rnd.below(70000)));
        std::string to = rnd.one(4) ? words(9) : config.msg_mycall;
        if (rnd.one(3))
            for (char &c : to)
                c = char(tolower(c));
        to.resize(rnd.one(20) ? rnd.below(12) : 9, ' ');
        const std::string line = std::string(rnd.one(20) ? config.msg_mycall : "HS5TQA-1") + ">APRS" +
                                 (rnd.one(2) ? ",WIDE1-1*" : "") + (rnd.one(20) ? ":" : "::") + to +
                                 (rnd.one(20) ? "" : ":") + body;
        handleIncomingAPRS(line.c_str());
        break;
    }
    }
    printChat();
    drops(before);
}

static void address(AX25Call &call)
{
    static const char *const marked[] = {"TCPIP", "TCPXX", "RFONLY", "NOGATE", "qAR", "I",
                                         "RS0ISS", "YBOX", "PSAT", "W3ADO", "tcpip"};
    call = {};
    if (rnd.one(25))
        strcpy(call.call, marked[rnd.below(11)]);
    else
        text(call.call, 6, callLetters);
    call.ssid = rnd.one(3) ? 0 : rnd.below(16);
}

static void igateCase()
{
    randomConfig();
    if (rnd.one(3))
        strcpy(config.igate_mycall, "HS5TQA");
    AX25Msg packet{};
    address(packet.src);
    address(packet.dst);
    packet.ctrl = rnd.one(30) ? 0x13 : AX25_CTRL_UI;
    packet.pid = rnd.one(30) ? 0xcf : AX25_PID_NOLAYER3;
    packet.rpt_count = rnd.below(9);
    packet.rpt_flags = rnd.next();
    for (auto &hop : packet.rpt_list)
        address(hop);
    std::string body = words(rnd.one(3) ? 200 : 60);
    if (rnd.one(3))
        body = "}" + std::string(rnd.one(8) ? "N0" : "N0CALL-7") + ">APRS," +
               (rnd.one(6) ? "TCPIP" : "WIDE1-1") + (rnd.one(2) ? "*:" : ":") + body;
    if (rnd.one(6))
        body.append(rnd.one(3) ? 255 : 0, 'x');
    if (rnd.one(4))
        body += rnd.one(2) ? "\r\n" : rnd.one(2) ? "\r" : "\n";
    if (rnd.one(20) && !body.empty())
        body[rnd.below(body.size())] = "\r\n\0"[rnd.below(3)];
    body.resize(std::min(body.size(), size_t(255))); // The size the golden was recorded with.
    memcpy(packet.info, body.data(), body.size());
    packet.len = body.size();
    queueFull = rnd.one(30);
    const int gated = igateProcess(packet);
    queueFull = false;
    out += gated ? "gated\n" : "refused\n";
}

// Rules of the message cipher that no recorded line shows.
static void cipherRules()
{
    using namespace fw::messages;
    const std::string digits = "00112233445566778899aAbBcCdDeEfF";
    MessageKey key;
    assert(parseKey(digits.c_str(), key) && key.bytes[0] == 0 && key.bytes[10] == 0xaa && key.bytes[15] == 0xff);
    // A key of any other length is refused, and nothing is sent with it.
    for (const std::string &text : {std::string(), digits.substr(0, 1), digits.substr(0, 31), digits + "0"})
        assert(!parseKey(text.c_str(), key));

    // Without its last block the text itself ends where the padding should be.
    const auto cut = [&](const std::string &text) {
        char base64[128], plain[128];
        assert(text.size() == 48);
        assert(encryptText(text, key, "W1AW", 7, base64, sizeof(base64)) == 88);
        const size_t length = decryptText({base64, 64}, key, "W1AW", 7, plain, sizeof(plain));
        assert(length == strlen(plain));
        return std::string(plain, length);
    };
    const std::string text(45, 'x');
    assert(cut(text + "\3\3\3") == text);
    assert(cut(text + "x\3\3").empty() && cut(text + "\3x\3").empty());
    assert(cut(text + "xx" + std::string(1, '\0')).empty() && cut(text + "xx\x11").empty());
    // A block has 16 bytes, so 17 equal ones are no padding.
    assert(cut(std::string(31, 'x') + std::string(17, '\x11')).empty());
}

struct Kind
{
    const char *name;
    void (*run)();
    unsigned share;
};
static const Kind kinds[] = {{"tracker", trackerCase, 4}, {"fixed", fixedCase, 2}, {"station", stationCase, 2},
                             {"status", statusCase, 1},   {"message", messageCase, 2}, {"igate", igateCase, 4}};

int main(int argc, char **argv)
{
    const bool all = argc > 1;
    const unsigned groups = all ? atoi(argv[1]) : 4;
    const uint64_t seed = argc > 2 ? strtoull(argv[2], nullptr, 10) : 1;
    msgQueue = messageRows;
    cipherRules();
    out.reserve(1 << 20);
    for (const auto &kind : kinds)
    {
        rnd.state = seed * 0x9e3779b97f4a7c15ull ^ kind.name[0] * 0x100000001b3ull;
        size_t used = 0, cases = 0;
        for (unsigned group = 0; group < groups * kind.share; ++group)
        {
            uint64_t hash = 0xcbf29ce484222325ull;
            for (unsigned i = 0; i < 250; ++i, ++cases)
            {
                out.clear();
                const size_t before = allocations;
                kind.run();
                used += allocations - before;
                for (unsigned char c : out)
                    hash = (hash ^ c) * 0x100000001b3ull;
                if (all || (!group && i < 12))
                    fputs(out.c_str(), stdout);
            }
            printf("%s %u %016llx\n", kind.name, group, (unsigned long long)hash);
        }
        fprintf(stderr, "%s: %.2f allocations per case\n", kind.name, double(used) / cases);
    }
}
