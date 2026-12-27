// Who the real NuS.cpp lets write and whom it sends to, without and with the pairing that a
// PIN asks for. The NimBLE stack itself refuses the writes by the properties checked here.
#include <cassert>
#include <cstdio>

#include <NimBLEDevice.h>

#include "NuS.hpp"

struct Port : NordicUARTService
{
    using NordicUARTService::onSubscribe;
};

struct Bench
{
    NimBLEServer server;
    Port port;
    Bench(bool required, bool fixedUuids)
    {
        NimBLEDevice::server = &server;
        NordicUARTService::requireAuthentication = required;
        if (fixedUuids)
            port.start();
        else
            port.start_uuid("service", "tx", "rx");
        assert(server.service.characteristics.size() == 2);
    }
    NimBLECharacteristic &tx() { return server.service.characteristics[0]; }
    NimBLECharacteristic &rx() { return server.service.characteristics[1]; }
    // Who got a notification since the last call, and every one of them the given bytes.
    std::vector<uint16_t> took(const std::string &bytes)
    {
        std::vector<uint16_t> peers;
        for (const auto &sent : tx().notified)
        {
            assert(sent.second == bytes);
            peers.push_back(sent.first);
        }
        tx().notified.clear();
        return peers;
    }
    size_t write(const std::string &bytes)
    {
        return port.write(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
    }
};

using Peers = std::vector<uint16_t>;
constexpr NimBLEConnInfo stranger{false, false}, justWorks{true, false}, paired{true, true};

// Without a PIN as before: an open write, and one notification for every connected peer.
static void open(bool fixedUuids)
{
    Bench bench(false, fixedUuids);
    assert(bench.tx().properties == NIMBLE_PROPERTY::NOTIFY && bench.rx().properties == NIMBLE_PROPERTY::WRITE);
    bench.server.peers = {{1, stranger}, {2, paired}};
    assert(bench.write("abc") == 3 && bench.took("abc") == Peers{everyPeer});
    assert(bench.port.send("def") == 3 && bench.took("def") == Peers{everyPeer});
    bench.tx().full = true;
    assert(bench.write("abc") == 0);
}

static void protectedByPin(bool fixedUuids)
{
    Bench bench(true, fixedUuids);
    assert(bench.tx().properties == NIMBLE_PROPERTY::NOTIFY);
    assert(bench.rx().properties ==
           (NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN));

    // Nobody who has not paired is sent anything, subscribed or not. The bytes count as sent.
    assert(bench.write("abc") == 3 && bench.took("abc").empty());
    bench.server.peers = {{1, stranger}, {3, justWorks}};
    bench.port.onSubscribe(&bench.tx(), bench.server.peers[1], 1);
    assert(bench.port.isConnected());
    assert(bench.write("abc") == 3 && bench.port.send("abc") == 3 && bench.port.print("abc") == 3);
    assert(bench.port.printf("abc%s", "") == 4);
    assert(bench.tx().notified.empty());
    assert(!NordicUARTService::serves(1) && !NordicUARTService::serves(3));

    // Beside them a paired peer gets it alone.
    bench.server.peers[2] = paired;
    assert(NordicUARTService::serves(2));
    assert(bench.write("abc") == 3 && bench.took("abc") == Peers{2});
    assert(bench.port.send("def") == 3 && bench.took("def") == Peers{2});

    // The peer that subscribed first is sent to as soon as it has paired.
    bench.server.peers[1] = paired;
    assert(bench.write("abc") == 3 && (bench.took("abc") == Peers{1, 2}));

    // A full stack is still told to the caller, who waits.
    bench.tx().full = true;
    assert(bench.write("abc") == 0);
}

static void retryAdvertising()
{
    NimBLEServer server;
    NimBLEDevice::server = &server;
    Port port;
    server.registerOk = false;
    assert(!port.start_uuid("service", "tx", "rx"));
    assert(port.registrationPending() && port.advertisingPending());
    assert(server.registrations == 1 && server.attempts == 0);
    server.registerOk = true;
    server.advertiseOk = false;
    assert(!port.start_uuid("service", "tx", "rx"));
    assert(!port.registrationPending() && server.registrations == 2);
    assert(port.advertisingPending() && server.attempts == 1);
    assert(server.service.characteristics.size() == 2);
    server.advertiseOk = true;
    assert(port.start_uuid("service", "tx", "rx"));
    assert(!port.advertisingPending() && server.attempts == 2);
    assert(port.start_uuid("service", "tx", "rx"));
    assert(server.attempts == 2 && server.service.characteristics.size() == 2);
    assert(server.registrations == 2);
}

int main()
{
    retryAdvertising();
    for (const bool fixedUuids : {false, true})
    {
        open(fixedUuids);
        protectedByPin(fixedUuids);
    }
    std::puts("Bluetooth: the Nordic UART service passed");
}
