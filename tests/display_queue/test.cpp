#include <cassert>
#include <cstring>
#include <cstdio>
#include <string>
#include <thread>
#include <set>
#include <Arduino.h>

#include "display/queue_internal.h"
#include "config.h"
#include <freertos/queue.h>

Configuration config = {};
std::atomic<unsigned> txGuardEntries{0};
thread_local bool txGuardHeld = false;
cppQueue queTxDisp(sizeof(txDisp), 5, FIFO);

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
    char info[] = "payload";
    const auto start = txGuardEntries.load();
    for (unsigned i = 0; i < 6; ++i)
        pushTxDisp(i, "TX", info);
    // Queue depth stays five, newest six is dropped; each push is guarded.
    assert(txGuardEntries == start + 6 && !txGuardHeld);
    for (unsigned i = 0; i < 5; ++i)
    {
        const auto before = txGuardEntries.load();
        txDisp packet;
        assert(hasTxDisplayPacket());
        assert(peekTxDisplayPacket(packet) && packet.tx_ch == i);
        assert(receiveTxDisplayPacket(packet) && packet.tx_ch == i);
        assert(txGuardEntries == before + 3 && !txGuardHeld);
    }
    assert(!hasTxDisplayPacket());

    // The longest station name fits, a longer one is not shown.
    txDisp named;
    pushTxDisp(1, "W1ABCDEFG-15", info);
    assert(receiveTxDisplayPacket(named) && !strcmp(named.name, "W1ABCDEFG-15") && !strcmp(named.info, info));
    pushTxDisp(1, "W1ABCDEFG-150", info);
    assert(!hasTxDisplayPacket());

    // Two producers race the sole consumer. The head cannot be overwritten
    // between peek and pop. Accepted records must be complete and unique.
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
    std::thread first(producer, 1), second(producer, 2);
    std::set<std::string> received;
    while (finished != 2 || hasTxDisplayPacket())
    {
        txDisp peeked, popped;
        if (peekTxDisplayPacket(peeked))
        {
            std::this_thread::yield();
            assert(receiveTxDisplayPacket(popped));
            assert(!memcmp(&peeked, &popped, sizeof(peeked)));
            int source, index;
            assert(sscanf(popped.info, "%d:%d", &source, &index) == 2);
            assert(source == popped.tx_ch && index >= 0 && index < 1000);
            assert(received.insert(popped.info).second);
        }
        else
            std::this_thread::yield();
    }
    first.join();
    second.join();
    assert(!received.empty() && !hasTxDisplayPacket() && !txGuardHeld);
}

int main()
{
    pushRxDisp("offline", 7);
    assert(!count);
    assert(!hasRxDisplayPacket());
    initDisplayQueue();
    for (size_t n = 1; n <= 314; ++n)
    {
        count = 0;
        std::string rf(n, 'R');
        const std::string expected = rf.substr(0, 299);
        pushRxDisp(rf.data(), n);
        rf.assign(n, 'X');
        pushRxDisp("INET", 4);
        pushRxDisp("next", 4);
        pushRxDisp("full", 4);
        assert(count == 3 && !queue[0].text[expected.size()]);
        assert(queue[0].text == expected);
        assert(!strcmp(queue[1].text, "INET"));
        assert(!strcmp(queue[2].text, "next"));
        DisplayPacket packet;
        assert(hasRxDisplayPacket());
        assert(peekDisplayPacket(packet) && packet.text == expected);
        pushRxDisp("retry-full", 10);
        assert(peekDisplayPacket(packet) && packet.text == expected);
        assert(count == 3);
        assert(receiveDisplayPacket(packet) && packet.text == expected);
        assert(receiveDisplayPacket(packet) && !strcmp(packet.text, "INET"));
        assert(receiveDisplayPacket(packet) && !strcmp(packet.text, "next"));
        assert(!hasRxDisplayPacket());
    }
    testTxQueue();
    puts("Display queue passed: 314 lengths, owned copies, zero wait, full queue and guarded TX traffic");
}
