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
    using NordicUARTStream::onSubscribe;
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

    const auto oldSession = port.inputSession();
    peerWrites("unfinished");
    peerWrites("next");
    bool gap = false;
    assert(!port.available() && port.inputSession(&gap) != oldSession && gap);
    peerWrites("recovered");
    const auto recovered = port.inputSession(&gap);
    assert(gap && drain() == "recovered");

    // A failed value copy loses input just like a timed-out writer.
    NimBLECharacteristic bad;
    NimBLEConnInfo sender;
    bad.value.bytes = "lost";
    bad.failCopy = true;
    port.onWrite(&bad, sender);
    assert(port.inputSession(&gap) != recovered && gap && !port.available());

    // Only the last unsubscribe discards unread bytes.
    const auto before = port.inputSession();
    peerWrites("old");
    assert(port.read() == 'o');
    port.onUnsubscribe(1);
    assert(port.peek() == 'l' && port.inputSession() == before);
    port.onUnsubscribe(0);
    assert(port.inputSession(&gap) != before && !gap && drain().empty());
    port.onSubscribe(1);
    peerWrites("new");
    assert(port.readForSession(before) == -1 && port.available() == 3);
    const auto current = port.inputSession();
    assert(port.readForSession(current) == 'n' && drain() == "ew");
    assert(port.readForSession(current) == -1);
    // Exercise both directions of the handoff without joining between writes.
    constexpr int packets = 2000;
    std::thread writer([] {
        NimBLECharacteristic rx;
        NimBLEConnInfo peer;
        for (int i = 0; i < packets; ++i)
        {
            rx.value.bytes.assign(1 + i % 127, static_cast<char>(i));
            port.onWrite(&rx, peer);
        }
    });
    port.setTimeout(2000);
    for (int i = 0; i < packets; ++i)
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (!port.available())
        {
            assert(std::chrono::steady_clock::now() < until);
            std::this_thread::yield();
        }
        const int count = 1 + i % 127;
        assert(port.available() == count && port.peek() == (i & 255));
        assert(port.read() == (i & 255));
        uint8_t bytes[127];
        assert(port.readBytes(bytes, count - 1) == size_t(count - 1));
        for (int j = 0; j < count - 1; ++j)
            assert(bytes[j] == (i & 255));
    }
    writer.join();

    // A reader waiting for the rest of a packet must return on disconnect.
    port.setTimeout(ULONG_MAX);
    peerWrites("z");
    uint8_t bytes[2];
    auto reader = std::async(std::launch::async, [&] { return port.readBytes(bytes, 2); });
    while (port.available())
        std::this_thread::yield();
    port.onUnsubscribe(0);
    assert(reader.wait_for(std::chrono::seconds(2)) == std::future_status::ready);
    assert(reader.get() == 1 && bytes[0] == 'z');
    port.onSubscribe(1);
    peerWrites("ok");
    assert(drain() == "ok");
    port.setTimeout(1);
    assert(!port.readBytes(bytes, 2));
    std::puts("Bluetooth: the Nordic UART stream passed");
}
