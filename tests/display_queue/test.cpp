#include <cassert>
#include <cstring>
#include <cstdio>
#include <string>
#include <thread>
#include <Arduino.h>

#include "display/queue_internal.h"
#include "aprs/packet_type.h"
#include "config.h"
#include <freertos/queue.h>

Configuration config = {};
std::atomic<unsigned> txGuardEntries{0};
thread_local bool txGuardHeld = false;

static DisplayPacket queue[3];
static size_t count;
QueueHandle_t xQueueCreateStatic(UBaseType_t depth, size_t size, uint8_t *storage, StaticQueue_t *control)
{
    assert(depth == 3 && size == sizeof(DisplayPacket));
    assert(storage && control);
    return queue;
}

int xQueueSend(QueueHandle_t handle, const DisplayPacket *item, unsigned wait)
{
    assert(handle == queue && wait == 0);
    if (count == 3)
        return 0;
    queue[count++] = *item;
    return pdPASS;
}

int xQueuePeek(QueueHandle_t handle, DisplayPacket *item, unsigned wait)
{
    assert(handle == queue && wait == 0);
    if (count == 0)
        return 0;
    *item = queue[0];
    return pdPASS;
}

int xQueueReceive(QueueHandle_t handle, DisplayPacket *item, unsigned wait)
{
    if (!xQueuePeek(handle, item, wait))
        return 0;
    --count;
    memmove(queue, queue + 1, count * sizeof(DisplayPacket));
    return pdPASS;
}

UBaseType_t uxQueueMessagesWaiting(QueueHandle_t handle)
{
    assert(handle == queue);
    return count;
}

static void testTxQueue()
{
    config.tx_display = true;
    char first[] = "first", second[] = "second";
    txDisp packet;
    const auto next = [&packet] {
        const uint32_t ticket = peekTxDisplayPacket(packet);
        removeTxDisplayPacket(ticket);
        return ticket != 0;
    };
    const auto start = txGuardEntries.load();
    for (unsigned i = 0; i < 6; ++i)
        pushTxDisp(i, "TX", first);
    assert(txGuardEntries == start + 6 && !txGuardHeld);
    // There is room for five. The oldest one is gone.
    for (unsigned i = 1; i < 6; ++i)
    {
        assert(next() && packet.tx_ch == i);
        assert(!txGuardHeld);
    }
    assert(!next());

    // Of the same kind only the newest one waits, behind the others.
    pushTxDisp(1, "TX IGATE", first);
    pushTxDisp(1, "WX REPORT", first);
    pushTxDisp(2, "TX IGATE", first);
    pushTxDisp(1, "TX IGATE", second);
    assert(next() && !strcmp(packet.name, "WX REPORT"));
    assert(next() && packet.tx_ch == 2 && !strcmp(packet.info, first));
    assert(next() && packet.tx_ch == 1 && !strcmp(packet.name, "TX IGATE") && !strcmp(packet.info, second));
    assert(!next());

    // One that comes while the last of its kind is drawn stays for its own turn.
    pushTxDisp(1, "TX", first);
    const uint32_t drawn = peekTxDisplayPacket(packet);
    pushTxDisp(1, "TX", second);
    removeTxDisplayPacket(drawn);
    assert(next() && !strcmp(packet.info, second) && !next());

    // The longest station name fits, a longer one is not shown.
    pushTxDisp(1, "W1ABCDEFG-15", first);
    assert(next() && !strcmp(packet.name, "W1ABCDEFG-15") && !strcmp(packet.info, first));
    pushTxDisp(1, "W1ABCDEFG-150", first);
    assert(!next());

    // Two producers race the sole consumer. What it gets is complete, in order and
    // never the same one twice, and the last one of each always arrives.
    std::atomic<unsigned> finished{0};
    auto producer = [&finished](int source) {
        for (int i = 0; i < 1000; ++i)
        {
            char message[32];
            snprintf(message, sizeof(message), "%d:%d", source, i);
            pushTxDisp(source, "TX", message);
            std::this_thread::yield();
        }
        ++finished;
    };
    std::thread one(producer, 1), two(producer, 2);
    int last[3] = {-1, -1, -1};
    for (;;)
    {
        const bool over = finished == 2;
        const uint32_t ticket = peekTxDisplayPacket(packet);
        std::this_thread::yield();
        removeTxDisplayPacket(ticket);
        if (ticket)
        {
            int source, index;
            assert(sscanf(packet.info, "%d:%d", &source, &index) == 2);
            assert(source == packet.tx_ch && index > last[source]);
            last[source] = index;
        }
        else if (over)
            break;
    }
    one.join();
    two.join();
    assert(last[1] == 999 && last[2] == 999 && !txGuardHeld);
}

static void testFilter()
{
    const auto shown = [](uint16_t filter, const char *line) {
        config.dispFilter = filter;
        count = 0;
        const char *info = strchr(line, ':') + 1;
        pushRxDisp(line, strlen(line), pkgType(info));
        return count == 1;
    };
    const char *const x1j = "BFLD>APRS:BFLD!4903.50N/07201.75Wn", *const theNet = "BFLD>ID:TheNet X1J4 (BFLD)!4903.50N/07201.75Wn";
    const char *const values = "N0CALL>APRS:T#005,199,000,255,073,123,01101001";
    for (const char *const text : {x1j, theNet, "N0CALL>APRS:Testing text without a type",
                                   "N0CALL>APRS:}BFLD>APRS,TCPIP,N0CALL*:TheNet X1J4 (BFLD)!4903.50N/07201.75Wn"})
    {
        assert(shown(FILTER_POSITION, text) && shown(FILTER_STATUS, text) && shown(0xffff, text));
        assert(!shown(FILTER_TELEMETRY | FILTER_MESSAGE | FILTER_WX, text) && !shown(0, text));
    }
    assert(shown(FILTER_TELEMETRY, values) && !shown(FILTER_POSITION | FILTER_STATUS, values));
    assert(shown(FILTER_POSITION, "N0CALL>APRS:!4903.50N/07201.75W-") && !shown(FILTER_STATUS, "N0CALL>APRS:!4903.50N/07201.75W-"));
    assert(shown(FILTER_THIRDPARTY, "N0CALL>APRS:}BFLD>APRS:>text") && shown(FILTER_THIRDPARTY, "N0CALL>APRS:}BFLD>APRS:text"));
    config.rx_display = false;
    assert(!shown(0xffff, values));
    config.rx_display = true;
    count = 0;
}

static void testToUs()
{
    config.dispFilter = 0xffff;
    strcpy(config.msg_mycall, "N0CALL-7");
    const auto toUs = [](const char *line) {
        count = 0;
        pushRxDisp(line, strlen(line), pkgType(strchr(line, ':') + 1));
        assert(count == 1);
        return queue[0].toUs;
    };
    assert(toUs("W1AW>APRS::N0CALL-7 :Hello{12") && toUs("W1AW>APRS::n0call-7 :Hello"));
    assert(toUs("IGATE>APRS:}W1AW>APRS,TCPIP,IGATE*::N0CALL-7 :Hello"));
    assert(!toUs("W1AW>APRS::N0CALL   :Hello") && !toUs("W1AW>APRS::N0CALL-7 :ack12") && !toUs("W1AW>APRS::N0CALL-7 :rej12"));
    assert(!toUs("N0CALL-7>APRS::N0CALL-7 :Hello") && !toUs("W1AW>APRS:>N0CALL-7") && !toUs("W1AW>APRS:!4903.50N/07201.75W-"));
    // The filter comes first. A full line is as good as a cut one.
    config.dispFilter = FILTER_POSITION;
    count = 0;
    const char *const line = "W1AW>APRS::N0CALL-7 :Hello";
    pushRxDisp(line, strlen(line), pkgType(strchr(line, ':') + 1));
    assert(!count);
    config.dispFilter = 0xffff;
    pushRxDisp((line + std::string(400, 'x')).c_str(), strlen(line) + 400, FILTER_MESSAGE);
    assert(queue[0].toUs);
    count = 0;
}

int main()
{
    config.rx_display = true;
    config.dispFilter = 0xffff;
    pushRxDisp("offline", 7, FILTER_STATUS);
    assert(!count);
    assert(!hasRxDisplayPacket());
    initDisplayQueue();
    for (size_t n = 1; n <= 314; ++n)
    {
        count = 0;
        std::string rf(n, 'R');
        const std::string expected = rf.substr(0, 299);
        pushRxDisp(rf.data(), n, FILTER_STATUS);
        rf.assign(n, 'X');
        pushRxDisp("INET", 4, FILTER_STATUS);
        pushRxDisp("next", 4, FILTER_STATUS);
        pushRxDisp("full", 4, FILTER_STATUS);
        assert(count == 3 && !queue[0].text[expected.size()]);
        assert(queue[0].text == expected);
        assert(!strcmp(queue[1].text, "INET"));
        assert(!strcmp(queue[2].text, "next"));
        DisplayPacket packet;
        assert(hasRxDisplayPacket());
        assert(peekDisplayPacket(packet) && packet.text == expected);
        pushRxDisp("retry-full", 10, FILTER_STATUS);
        assert(peekDisplayPacket(packet) && packet.text == expected);
        assert(count == 3);
        assert(receiveDisplayPacket(packet) && packet.text == expected);
        assert(receiveDisplayPacket(packet) && !strcmp(packet.text, "INET"));
        assert(receiveDisplayPacket(packet) && !strcmp(packet.text, "next"));
        assert(!hasRxDisplayPacket());
    }
    testFilter();
    testToUs();
    testTxQueue();
    puts("Display queue passed: 314 lengths, owned copies, zero wait, full queue and guarded TX traffic");
}
