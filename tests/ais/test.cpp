// AIS reports to APRS objects. The published sentences are the usual
// decoder examples (gpsd AIVDM page and AIS decoder test sets); the cases
// with a value not available patch one of them and renew its checksum.
#include "Arduino.h"
#include "ais.h"
#include <memory>

using Bytes = std::vector<uint8_t>;
int taskId = 0;
extern "C" time_t time(time_t *out) noexcept
{
    constexpr time_t fixed = 1797856200; // 2026-12-21 12:30 UTC
    if (out)
        *out = fixed;
    return fixed;
}

// ais.cpp allocates its ship table with calloc; the linker sends it here.
static bool heapFull = false;
static std::vector<size_t> tables;
extern "C" void *__real_calloc(size_t count, size_t size);
extern "C" void *__wrap_calloc(size_t count, size_t size)
{
    if (heapFull)
        return nullptr;
    tables.push_back(count * size);
    return __real_calloc(count, size);
}

static int failures = 0;
static void expect(const char *name, const std::string &got, const std::string &want)
{
    if (got == want)
        return;
    printf("FAIL %s\n  got  %s\n  want %s\n", name, got.c_str(), want.c_str());
    failures++;
}

// One workspace for every message, as in the poll task: a result must not
// depend on what an earlier message left behind.
static AisWorkspace work;

static std::string result()
{
    const size_t length = ais2aprs(work);
    return std::string(work.packet, length);
}

static std::string convert(const std::string &sentence)
{
    snprintf(work.nmea, sizeof(work.nmea), "%s", sentence.c_str());
    return result();
}

static std::string convertBits(const Bytes &message)
{
    // The radio leaves the two FCS bytes behind the payload.
    std::unique_ptr<uint8_t[]> copy(new uint8_t[message.size() + 2]());
    std::copy(message.begin(), message.end(), copy.get());
    ais_to_nmea(copy.get(), message.size(), work.nmea, sizeof(work.nmea));
    return result();
}

static int sextet(char c)
{
    return c <= 'W' ? c - '0' : c - '`' + 40;
}

static void setField(Bytes &message, unsigned start, unsigned length, uint32_t value)
{
    for (unsigned i = 0; i < length; i++)
    {
        const unsigned bit = start + i;
        const uint8_t mask = 0x80 >> (bit % 8);
        if ((value >> (length - 1 - i)) & 1)
            message[bit / 8] |= mask;
        else
            message[bit / 8] &= ~mask;
    }
}

static void setText(Bytes &message, unsigned start, const std::string &text)
{
    for (size_t i = 0; i < text.size(); i++)
        setField(message, start + i * 6, 6, text[i] & 0x3f);
}

// The message bits of a sentence whose payload has no fill bits.
static Bytes bits(const std::string &sentence)
{
    const size_t start = sentence.find(",A,") != std::string::npos ? sentence.find(",A,") + 3 : sentence.find(",B,") + 3;
    const std::string payload = sentence.substr(start, sentence.rfind(',') - start);
    Bytes message(payload.size() * 6 / 8);
    for (size_t i = 0; i < payload.size(); i++)
        setField(message, i * 6, 6, sextet(payload[i]));
    return message;
}

static const std::string classA = "!AIVDM,1,1,,A,15RTgt0PAso;90TKcjM8h6g208CQ,0*4A";
static const std::string head = "APAIS>APE32L:;371798000*211230z4822.89N/12323.72Ws";

struct Report
{
    unsigned speedAt, speedBits, speedUnknown;
    unsigned courseAt, courseBits, courseUnknown;
};
static constexpr Report classAFields{50, 10, 1023, 116, 12, 3600};
static constexpr Report longRangeFields{79, 6, 63, 85, 9, 360};

// Speed not available omits the extension; course not available is 000.
static void unknownCombinations(const char *name, const std::string &sentence, const Report &r,
                                const std::string &prefix, const std::string &speed)
{
    const Bytes original = bits(sentence);
    Bytes message = original;
    setField(message, r.courseAt, r.courseBits, r.courseUnknown);
    expect((std::string(name) + " course unknown").c_str(), convertBits(message), prefix + "000/" + speed);
    setField(message, r.speedAt, r.speedBits, r.speedUnknown);
    expect((std::string(name) + " both unknown").c_str(), convertBits(message), prefix);
    message = original;
    setField(message, r.speedAt, r.speedBits, r.speedUnknown);
    expect((std::string(name) + " speed unknown").c_str(), convertBits(message), prefix);
}

static Bytes voyage(uint32_t mmsi, const std::string &name, const std::string &callsign, const std::string &destination)
{
    Bytes message(53);
    setField(message, 0, 6, 5);
    setField(message, 8, 30, mmsi);
    setText(message, 70, callsign);
    setText(message, 112, name);
    setText(message, 302, destination);
    return message;
}

// The comment that a position report of this ship gets.
static std::string comment(uint32_t mmsi)
{
    Bytes message = bits(classA);
    setField(message, 8, 30, mmsi);
    const std::string packet = convertBits(message);
    return packet.size() < head.size() ? "no packet" : packet.substr(head.size() + 7);
}

// The table holds the 64 ships that were updated last.
static void shipTable()
{
    constexpr uint32_t first = 200000000;
    constexpr int capacity = 64;
    auto name = [](int i) { return "SHIP " + std::to_string(i); };

    expect("no table yet", comment(first), "");
    heapFull = true;
    expect("voyage without memory", convertBits(voyage(first, "LOST", "A1", "")), "");
    expect("position without memory", comment(first), "");
    heapFull = false;
    expect("no table for positions", std::to_string(tables.size()), "0");

    for (int i = 0; i < capacity; i++)
        convertBits(voyage(first + i, name(i), "C" + std::to_string(i), i % 2 ? "PORT" : ""));
    for (int i = 0; i < capacity; i++)
        expect("ship in a full table", comment(first + i),
               name(i) + (i % 2 ? ",C" : ", C") + std::to_string(i) + (i % 2 ? ",DX:PORT" : ""));
    expect("unknown ship", comment(first + capacity), "");

    // An update keeps one entry and makes ship 1 the oldest.
    convertBits(voyage(first, "RENAMED", "C0", "HARBOR"));
    expect("updated ship", comment(first), "RENAMED,C0,DX:HARBOR");
    expect("update replaces no ship", comment(first + 1), name(1) + ",C1,DX:PORT");
    convertBits(voyage(first + capacity, "NEW", "N1", ""));
    expect("new ship", comment(first + capacity), "NEW, N1");
    expect("oldest ship replaced", comment(first + 1), "");
    expect("updated ship kept", comment(first), "RENAMED,C0,DX:HARBOR");
    expect("second oldest kept", comment(first + 2), name(2) + ", C2");

    // Ten digits are no MMSI: no entry, and no match with the first nine.
    convertBits(voyage(1000000000, "TEN DIGITS", "T1", ""));
    expect("ten digits", comment(1000000000), "");
    expect("first nine digits", comment(100000000), "");
    expect("ten digits replace no ship", comment(first + 2), name(2) + ", C2");

    // Every ship replaced in turn, always in the same storage.
    for (int i = 0; i < 1000; i++)
        convertBits(voyage(first + 1000 + i, name(i), "X", ""));
    for (int i = 0; i < 1000; i++)
        expect("last ships", comment(first + 1000 + i), i < 1000 - capacity ? "" : name(i) + ", X");
    expect("one allocation", std::to_string(tables.size()), "1");
    expect("table bytes", std::to_string(tables.empty() ? 0 : tables[0]), "4096");
}

int main()
{
    // Unchanged reports.
    expect("class A", convert(classA), head + "224/012");
    expect("class A bits", convertBits(bits(classA)), head + "224/012");
    expect("class A stopped", convert("!AIVDM,1,1,,B,177KQJ5000G?tO`K>RA1wUbN0TKH,0*5C"),
           "APAIS>APE32L:;477553000*211230z4734.96N/12220.74Ws051/000");
    const std::string longRange = "!AIVDM,1,1,,B,KC5E2b@U19PFdLbMuc5=ROv62<7m,0*16";
    const std::string longRangeHead = "APAIS>APE32L:;206914217*211230z0450.40N\\13701.39Es";
    expect("long range", convert(longRange), longRangeHead + "167/057");

    // Messages that carry no speed or course field we read.
    expect("base station", convert("!AIVDM,1,1,,A,403OviQuMGCqWrRO9>E6fE700@GO,0*4D"),
           "APAIS>APE32L:;003669702*211230z3653.02N\\07621.14WL");
    expect("class B", convert("!AIVDM,1,1,,A,B52K>;h00Fc>jpUlNV@ikwpUoP06,0*4C"),
           "APAIS>APE32L:;338087471*211230z4041.07N/07404.32WY");

    unknownCombinations("class A", classA, classAFields, head, "012");
    unknownCombinations("long range", longRange, longRangeFields, longRangeHead, "057");

    // SAR aircraft: type 9 has the same layout with whole knots.
    Bytes aircraft = bits(classA);
    setField(aircraft, 0, 6, 9);
    const std::string aircraftHead = "APAIS>APE32L:;371798000*211230z4822.89N/12323.72W'";
    expect("aircraft", convertBits(aircraft), aircraftHead + "224/123");
    setField(aircraft, 50, 10, 1022); // 1022 knots or more
    expect("aircraft too fast for three digits", convertBits(aircraft), aircraftHead);
    setField(aircraft, 50, 10, 999);
    expect("aircraft fastest", convertBits(aircraft), aircraftHead + "224/999");

    // Course values 3601 to 4095 and 361 to 511 are not directions.
    Bytes reserved = bits(classA);
    setField(reserved, 116, 12, 4095);
    expect("reserved course", convertBits(reserved), head + "000/012");
    setField(reserved, 116, 12, 3599);
    expect("largest course", convertBits(reserved), head + "359/012");
    // Due north is 360: APRS101 keeps 000 for an unknown course.
    for (unsigned raw : {0U, 9U}) {
        setField(reserved, 116, 12, raw);
        expect("north", convertBits(reserved), head + "360/012");
    }
    setField(reserved, 116, 12, 10);
    expect("one degree", convertBits(reserved), head + "001/012");
    reserved = bits(longRange);
    setField(reserved, 85, 9, 0);
    expect("long range north", convertBits(reserved), longRangeHead + "360/057");
    setField(reserved, 85, 9, 511);
    expect("reserved long range course", convertBits(reserved), longRangeHead + "000/057");

    shipTable();

    // Longest names in a type 5 message, then a position from that ship.
    expect("voyage data", convertBits(voyage(371798000, "TWENTY CHARACTER SHI", "CALL567", "TWENTY CHARACTER DES")), "");
    expect("longest comment", convert(classA), head + "224/012TWENTY CHARACTER SHI,CALL567,DX:TWENTY CHARACTER DES");
    Bytes unknown = bits(classA);
    setField(unknown, 50, 10, 1023);
    expect("comment without extension", convertBits(unknown), head + "TWENTY CHARACTER SHI,CALL567,DX:TWENTY CHARACTER DES");

    // Broken sentences return nothing.
    expect("no fill field", convert("!AIVDM,1,1,,A,15RTgt0PAso;90TKcjM8h6g208CQ*56").substr(0, 5), "APAIS");
    expect("bad checksum", convert("!AIVDM,1,1,,A,15RTgt0PAso;90TKcjM8h6g208CQ,0*4B"), "");
    expect("empty", convert(""), "");
    expect("too long", convert("!" + std::string(400, '0') + "*00"), "");

    // Any bits of any length: the sanitizers check every buffer.
    uint32_t seed = 1;
    auto next = [&] { seed = seed * 1664525 + 1013904223; return seed >> 16; };
    size_t longest = 0;
    for (int round = 0; round < 60000; round++)
    {
        Bytes message(1 + next() % 255);
        const unsigned style = next() % 4;
        for (auto &b : message)
            b = style == 0 ? 0xff : style == 1 ? 0 : next();
        // Few ships, so that names saved by type 5 meet later positions.
        setField(message, 0, 6, next() % 8 ? next() % 28 : 5);
        if (message.size() >= 5)
            setField(message, 8, 30, 990000000 + next() % 50);
        longest = std::max(longest, convertBits(message).size());
    }
    if (longest < 100)
        expect("fuzz reached named ships", std::to_string(longest), "100 or more");

    if (failures)
        return 1;
    printf("AIS conversion passed, longest packet %zu\n", longest);
    return 0;
}
