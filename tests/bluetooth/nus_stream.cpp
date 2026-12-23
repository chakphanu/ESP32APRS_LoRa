// The receive side of the real NuStream.cpp. The writes of a peer arrive in the NimBLE host
// task, which must never stay in onWrite() when nothing is left to read.
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <thread>

#include "NuStream.hpp"

unsigned long millis() { return 0; }
// ESP32's C library supplies these on the device, for String.
extern "C" char *ltoa(long, char *, int);
extern "C" char *ultoa(unsigned long, char *, int);
extern "C" char *itoa(int value, char *out, int base) { return ltoa(value, out, base); }
extern "C" char *utoa(unsigned int value, char *out, int base) { return ultoa(value, out, base); }
// NuS.cpp sends and counts the subscriptions, and needs the whole server for that.
void NordicUARTService::onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &, uint16_t) {}
size_t NordicUARTService::write(const uint8_t *, size_t size) { return size; }

struct Port : NordicUARTStream
{
    using NordicUARTStream::onUnsubscribe;
    using NordicUARTStream::onWrite;
};
static Port port;

// One write of the peer. It has to come back although nobody reads meanwhile.
static void peerWrites(const std::string &bytes)
{
    static NimBLECharacteristic rx;
    static NimBLEConnInfo peer;
    rx.value.bytes = bytes;
    std::promise<void> done;
    auto back = done.get_future();
    std::thread host([&] {
        port.onWrite(&rx, peer);
        done.set_value();
    });
    if (back.wait_for(std::chrono::seconds(2)) != std::future_status::ready)
    {
        std::fprintf(stderr, "the host task hangs in a write of %zu bytes\n", bytes.size());
        std::_Exit(1);
    }
    host.join();
}

// Empties the port byte by byte, as serviceBluetooth() does.
static std::string drain()
{
    std::string got;
    for (int c; (c = port.read()) >= 0;)
        got += static_cast<char>(c);
    return got;
}

int main()
{
    // An empty write leaves no trace: nothing to read, and the next one gets in.
    peerWrites("");
    assert(port.available() == 0 && port.read() == -1);
    peerWrites("ab");
    assert(drain() == "ab");
    // Nor between the bytes of another write.
    peerWrites("cd");
    assert(port.read() == 'c');
    peerWrites("");
    assert(port.available() == 1 && drain() == "d");

    // A peer left with bytes unread. Emptying the port lets the next connection write.
    peerWrites("old");
    assert(port.read() == 'o');
    port.onUnsubscribe(0);
    assert(drain() == "ld");
    peerWrites("new");
    assert(drain() == "new");
    std::puts("Bluetooth: the Nordic UART stream passed");
}
