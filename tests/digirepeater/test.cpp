// The digipeater puts its own call into a path only while the path has room.
#include "main.h"
#include <initializer_list>
#include "digirepeater.h"
#include <cassert>
#include <cstdio>

extern digiTLMType digiLog;
Configuration config{"N0CALL", 3};

static AX25Msg packet(uint8_t dstSsid, unsigned hops, const char *first, uint8_t firstSsid)
{
    AX25Msg msg{};
    std::strcpy(msg.src.call, "W1AW");
    std::strcpy(msg.dst.call, "APRS");
    msg.dst.ssid = dstSsid;
    msg.len = 5;
    msg.rpt_count = hops;
    for (unsigned i = 0; i < hops; ++i)
    {
        std::snprintf(msg.rpt_list[i].call, sizeof(msg.rpt_list[i].call), "HOP%u", i);
        msg.rpt_list[i].ssid = i;
    }
    if (hops && first)
    {
        std::strcpy(msg.rpt_list[0].call, first);
        msg.rpt_list[0].ssid = firstSsid;
    }
    std::strcpy(reinterpret_cast<char *>(msg.info), "hello");
    return msg;
}

// Our call goes to the front and the others move up, with a path of up to 7.
static void inserted(AX25Msg &msg, unsigned hops)
{
    assert(digiProcess(msg) == 2);
    assert(msg.rpt_count == hops + 1 && msg.rpt_flags == 1);
    assert(!std::strcmp(msg.rpt_list[0].call, "N0CALL") && msg.rpt_list[0].ssid == 3);
    for (unsigned i = 2; i <= hops; ++i)
    {
        char call[7];
        std::snprintf(call, sizeof(call), "HOP%u", i - 1);
        assert(!std::strcmp(msg.rpt_list[i].call, call) && msg.rpt_list[i].ssid == i - 1);
    }
    assert(!std::strcmp(reinterpret_cast<char *>(msg.info), "hello"));
}

// Refusing a trace must leave the original path and hop budget intact.
static void dropped(AX25Msg &msg)
{
    const AX25Msg original = msg;
    const unsigned before = digiLog.DropRx;
    assert(digiProcess(msg) == 0 && digiLog.DropRx == before + 1);
    assert(msg.dst.ssid == original.dst.ssid && msg.rpt_count == original.rpt_count);
    assert(msg.rpt_flags == original.rpt_flags);
    assert(!std::memcmp(msg.rpt_list, original.rpt_list, sizeof(msg.rpt_list)));
    assert(!std::strcmp(reinterpret_cast<char *>(msg.info), "hello"));
}

static void destinationTrace()
{
    AX25Msg msg = packet(3, 0, nullptr, 0);
    for (unsigned station = 1; station <= 3; ++station)
    {
        config.digi_ssid = station;
        assert(digiProcess(msg) == 2);
        assert(msg.dst.ssid == 3 - station && msg.rpt_count == station);
        assert(msg.rpt_flags == (1u << station) - 1);
        for (unsigned i = 0; i < station; ++i)
        {
            assert(!std::strcmp(msg.rpt_list[i].call, "N0CALL"));
            assert(msg.rpt_list[i].ssid == i + 1);
        }
        if (station == 2)
        {
            config.digi_ssid = 1;
            dropped(msg);
        }
    }
    assert(digiProcess(msg) == 0 && msg.dst.ssid == 0 && msg.rpt_count == 3);

    // Append to a used prefix and refuse another station when all slots are used.
    msg = packet(2, 7, nullptr, 0);
    msg.rpt_flags = 0x7f;
    assert(digiProcess(msg) == 2 && msg.dst.ssid == 1 && msg.rpt_count == 8);
    assert(msg.rpt_flags == 0xff && !std::strcmp(msg.rpt_list[7].call, "N0CALL"));
    config.digi_ssid = 4;
    dropped(msg);
    config.digi_ssid = 3;

    // A direct request needs no extra slot, even on a full path.
    msg = packet(2, 8, nullptr, 0);
    msg.rpt_flags = 0x7f;
    msg.rpt_list[7] = {"N0CALL", 3};
    assert(digiProcess(msg) == 1 && msg.dst.ssid == 1 && msg.rpt_count == 8 && msg.rpt_flags == 0xff);
    dropped(msg);

    // Insert between used and pending hops without losing any pending address.
    msg = packet(2, 3, nullptr, 0);
    msg.rpt_flags = 1;
    assert(digiProcess(msg) == 2 && msg.dst.ssid == 1 && msg.rpt_count == 4 && msg.rpt_flags == 3);
    assert(!std::strcmp(msg.rpt_list[0].call, "HOP0") && !std::strcmp(msg.rpt_list[1].call, "N0CALL"));
    assert(!std::strcmp(msg.rpt_list[2].call, "HOP1") && !std::strcmp(msg.rpt_list[3].call, "HOP2"));
    dropped(msg);
}

int main()
{
    destinationTrace();
    for (const char *hop : {"TCPIP", "tcpip", "TCPXX", "TcpXx", "qAR", "QAR", "qaO"})
        for (unsigned ssid = 0; ssid <= 7; ++ssid)
        {
            AX25Msg blocked = packet(ssid, 2, "WIDE1", 1);
            std::strcpy(blocked.rpt_list[1].call, hop);
            dropped(blocked);
            blocked.rpt_flags = 3;
            dropped(blocked);
        }

    // Similar calls and markers specific to the IGate do not bar an RF trace.
    for (const char *hop : {"TCP", "TCPIPX", "TCPXX1", "qA", "qAR1", "RFONLY", "NOGATE", "I", "RS0ISS"})
    {
        AX25Msg trace = packet(1, 1, hop, 0);
        inserted(trace, 1);
        assert(!std::strcmp(trace.rpt_list[1].call, hop));
    }

    for (unsigned ssid = 0; ssid <= 8; ++ssid)
        for (unsigned hops : {0u, 1u})
        {
            AX25Msg trace = packet(ssid, hops, nullptr, 0);
            if (ssid && ssid < 8)
            {
                inserted(trace, hops);
                assert(trace.dst.ssid == ssid - 1);
            }
            else
                assert(digiProcess(trace) == 0 && trace.dst.ssid == ssid);
        }

    // Destination SSID trace.
    AX25Msg msg = packet(2, 7, nullptr, 0);
    inserted(msg, 7);
    msg = packet(2, 8, nullptr, 0);
    dropped(msg);

    // TRACEn-N with hops left.
    msg = packet(0, 7, "TRACE3", 3);
    inserted(msg, 7);
    assert(!std::strcmp(msg.rpt_list[1].call, "TRACE3") && msg.rpt_list[1].ssid == 2);
    msg = packet(0, 8, "TRACE3", 3);
    dropped(msg);

    // Where our call only takes the place of the hop, a full path is fine.
    msg = packet(0, 8, "WIDE1", 1);
    assert(digiProcess(msg) == 2 && msg.rpt_count == 8 && !std::strcmp(msg.rpt_list[0].call, "N0CALL"));
    msg = packet(0, 8, "TRACE1", 1);
    assert(digiProcess(msg) == 2 && msg.rpt_count == 8 && !std::strcmp(msg.rpt_list[0].call, "N0CALL"));

    puts("Digipeater passed");
    return 0;
}
