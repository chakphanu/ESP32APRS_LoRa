#include <cassert>
#include <cstring>
#include <cstdio>
#include <string>

#include "display/queue_internal.h"
#include "config.h"
#include <freertos/queue.h>

Configuration config = {};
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

int xQueueReceive(QueueHandle_t handle, DisplayPacket *item, unsigned wait)
{
    assert(handle == queue && wait == 0);
    if (count == 0)
        return 0;
    *item = queue[0];
    --count;
    memmove(queue, queue + 1, count * sizeof(DisplayPacket));
    return pdPASS;
}

UBaseType_t uxQueueMessagesWaiting(QueueHandle_t handle)
{
    assert(handle == queue);
    return count;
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
        assert(receiveDisplayPacket(packet) && packet.text == expected);
        assert(receiveDisplayPacket(packet) && !strcmp(packet.text, "INET"));
        assert(receiveDisplayPacket(packet) && !strcmp(packet.text, "next"));
        assert(!hasRxDisplayPacket());
    }
    puts("Display queue passed: 314 lengths, owned copies, zero wait and full queue");
}
