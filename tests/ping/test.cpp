// The memory and the socket of a ping: all that it takes it gives back.
#include "ping.h"
#include "lwip/sockets.h"
#include <cassert>
#include <cstdlib>
#include <cstring>

static int held = 0, taken = 0, sockets = 0;
static bool full = false, answers = true, reachable = true;
static uint8_t last[64];
static size_t lastSize = 0;

void *mem_malloc(mem_size_t size)
{
    if (full)
        return nullptr;
    ++held, ++taken;
    return std::malloc(size);
}
void mem_free(void *memory) { --held, std::free(memory); }
int testSocket() { return ++sockets, 3; }
void testClose() { --sockets; }
int testSend(const void *data, size_t size)
{
    assert(size <= sizeof(last));
    std::memcpy(last, data, lastSize = size);
    return reachable ? int(size) : -1;
}
int testReceive(void *data, size_t size, const socklen_t *addressSize)
{
    assert(*addressSize == sizeof(sockaddr_in)); // lwIP writes that much of the address.
    if (!answers || !lastSize)
        return -1;
    assert(size >= 20 + lastSize);
    std::memset(data, 0, 20);
    *static_cast<uint8_t *>(data) = 0x45;
    std::memcpy(static_cast<uint8_t *>(data) + 20, last, lastSize);
    const int length = 20 + int(lastSize);
    lastSize = 0;
    return length;
}

static bool ping()
{
    const bool answered = ping_start(IPAddress(0x010200c0), 2, 0, 0, 10);
    assert(held == 0 && sockets == 0);
    return answered;
}

int main()
{
    assert(ping() && taken == 2);
    answers = false;
    assert(!ping());
    reachable = false;
    assert(!ping());
    full = true;
    assert(!ping());
    std::puts("Ping passed");
}
