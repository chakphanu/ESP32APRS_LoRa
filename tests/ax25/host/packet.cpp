// Host integration test for the digipeater's AX25Msg -> TNC2 -> HDLC path.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "WString.h"
#include "AX25.h"
#include "stdlib_noniso.h"

// WString uses the ESP32 decimal conversion helper for SSIDs.
extern "C" char *utoa(unsigned int value, char *out, int base)
{
    assert(base == 10);
    sprintf(out, "%u", value);
    return out;
}

#include "aprs/packet.h"

#ifdef TEST_WRAP_REALLOC
static bool failNext;
static unsigned allocations;
extern "C" void *__real_realloc(void *, size_t);
extern "C" void *__wrap_realloc(void *p, size_t n)
{
    ++allocations;
    if (failNext)
    {
        failNext = false;
        return nullptr;
    }
    return __real_realloc(p, n);
}
#endif

static void checkReuse(const AX25Msg &normal, const char *expected)
{
    AX25Msg full{};
    strcpy(full.src.call, "HS0ABC");
    strcpy(full.dst.call, "APRS01");
    full.src.ssid = full.dst.ssid = 15;
    full.rpt_count = AX25_MAX_RPT;
    full.rpt_flags = 0xff;
    std::string reference = "HS0ABC-15>APRS01-15";
    for (unsigned i = 0; i < full.rpt_count; ++i)
    {
        strcpy(full.rpt_list[i].call, "WIDE12");
        full.rpt_list[i].ssid = 15;
        reference += ",WIDE12-15*";
    }
    full.len = AX25_MAX_INFO_LEN;
    memset(full.info, 'A', full.len);
    reference += ":" + std::string(full.len, 'A');
    assert(reference.size() == fw::aprs::tnc2Capacity);

    AX25Msg shortFrame = normal;
    shortFrame.len = 4;
    AX25Msg binary = normal;
    binary.info[3] = 0;
    String line;
    assert(line.reserve(fw::aprs::tnc2Capacity));
    const char *storage = line.c_str();
#ifdef TEST_WRAP_REALLOC
    const unsigned before = allocations;
#endif
    for (int pass = 0; pass < 100; ++pass)
    {
        assert(packet2Raw(line, full) == (int)reference.size());
        assert(!memcmp(line.c_str(), reference.c_str(), reference.size() + 1));
        assert(packet2Raw(line, normal) == (int)strlen(expected));
        assert(!strcmp(line.c_str(), expected));
        assert(!packet2Raw(line, shortFrame) && !line.length() && !line.c_str()[0]);
        assert(packet2Raw(line, binary) == (int)strlen(expected));
        assert(!memcmp(line.c_str() + line.length() - binary.len, binary.info, binary.len));
        assert(line.c_str() == storage);
    }
#ifdef TEST_WRAP_REALLOC
    assert(allocations == before);
    String fallback;
    failNext = true;
    assert(!fallback.reserve(fw::aprs::tnc2Capacity) && !failNext);
    assert(packet2Raw(fallback, normal) == (int)strlen(expected));
    failNext = true;
    assert(!packet2Raw(fallback, full) && !failNext);
    assert(!fallback.length() && !fallback.c_str()[0]);
    assert(packet2Raw(fallback, normal) == (int)strlen(expected));
    assert(!strcmp(fallback.c_str(), expected));
#endif
}

int main()
{
    AX25Msg msg{};
    strcpy(msg.src.call, "W1AW");
    strcpy(msg.dst.call, "APRS");
    strcpy(msg.rpt_list[0].call, "HS0ABC");
    strcpy(msg.rpt_list[1].call, "WIDE2");
    msg.rpt_list[1].ssid = 1;
    msg.rpt_count = 2;
    msg.rpt_flags = 1;
    memcpy(msg.info, ">On air", 7);
    msg.len = 7;

    String text;
    const char expected[] = "W1AW>APRS,HS0ABC*,WIDE2-1:>On air";
    const int len = packet2Raw(text, msg);
    assert(len == sizeof(expected) - 1 && text.length() == strlen(text.c_str()));
    assert(strcmp(text.c_str(), expected) == 0);

    uint8_t encoded[255], body[AX25_MAX_FRAME_LEN];
    const size_t n = ax25_encode_tnc2(encoded, sizeof(encoded), text.c_str(), len);
    assert(n == 42);
    size_t size = 0;
    hdlcDecodeAX25(body, size, encoded, n);
    assert(size == 39 && body[20] == 0xe0 && body[27] == 0x63);
    assert(memcmp(body + 30, msg.info, msg.len) == 0);
    checkReuse(msg, expected);
    puts("AX.25 packet conversion passed");
}
