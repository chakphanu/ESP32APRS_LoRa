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
    msg.len = 10;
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

// A full path cannot take one more: the frame is dropped.
static void dropped(AX25Msg &msg)
{
    const unsigned before = digiLog.DropRx;
    assert(digiProcess(msg) == 0);
    assert(digiLog.DropRx == before + 1 && msg.rpt_count == AX25_MAX_RPT && !msg.rpt_flags);
    assert(!std::strcmp(reinterpret_cast<char *>(msg.info), "hello"));
}

int main()
{
    for (const char *hop : {"TCPIP", "TCPXX", "qAR"})
        for (unsigned ssid = 0; ssid <= 7; ++ssid)
        {
            AX25Msg blocked = packet(ssid, 2, "WIDE1", 1);
            std::strcpy(blocked.rpt_list[1].call, hop);
            const unsigned before = digiLog.DropRx;
            assert(digiProcess(blocked) == 0 && digiLog.DropRx == before + 1);
            assert(blocked.dst.ssid == ssid && !blocked.rpt_flags && blocked.rpt_count == 2);
            assert(!std::strcmp(blocked.rpt_list[0].call, "WIDE1"));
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
