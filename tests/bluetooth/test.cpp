#include <cassert>
#include <cstdio>
#include <string>

#include "aprs/station.h"
#include "aprs/tx.h"
#include "at_command.h"
#include "commands/bt.h"
#include "config.h"
#ifdef CONFIG_IDF_TARGET_ESP32
#include <BluetoothSerial.h>
extern BluetoothSerial SerialBT; // bt.cpp defines it.
static MockSerial &port = SerialBT;
#else
#include <NimBLEDevice.h>
#include <NuSerial.hpp>
static MockNus nus;
MockNus &NuSerial = nus;
static MockSerial &port = nus;
#endif

Configuration config{};
bool settingsHeld = false;
void (*onLineEnd)() = nullptr;
void (*onReadByte)() = nullptr;
void (*onWriteBytes)() = nullptr;
MockSerial Serial0, Serial1;
unsigned long millis()
{
    static unsigned long now = 0;
    return now += 100; // For the timeout of readString().
}
void mockLog(const char *, ...) {}
// ESP32's C library supplies these on the device.
extern "C" char *ltoa(long, char *, int);
extern "C" char *ultoa(unsigned long, char *, int);
extern "C" char *itoa(int value, char *out, int base) { return ltoa(value, out, base); }
extern "C" char *utoa(unsigned int value, char *out, int base) { return ultoa(value, out, base); }

static std::string sent, frame, command, answer;
static uint8_t sentTo;
static size_t limit;
static AtSource source;
uint8_t fw::aprs::igateChannels() { return RF_CHANNEL | INET_CHANNEL; }
bool pkgTxPush(const char *info, size_t length, int, uint8_t channels, const DigiKey *)
{
    sent.assign(info, length);
    sentTo = channels;
    return true;
}
void KissParser::feed(uint8_t byte) { frame += static_cast<char>(byte); }
size_t kiss_wrapper(uint8_t (&out)[KISS_MAX_PACKET_LEN], const AX25Body &)
{
    out[0] = FEND;
    out[1] = 0;
    return 2;
}
String handleATCommand(String cmd, AtSource from, size_t replyLimit)
{
    command = cmd.c_str();
    source = from;
    limit = replyLimit;
    return answer.c_str();
}

static void receive(int mode, const std::string &bytes)
{
    config.bt_mode = mode;
    port.input = bytes;
    port.output = sent = frame = command = "";
    limit = 0;
    serviceBluetooth();
}

static std::string mirror(int mode, bool hasTnc2 = true)
{
    static uint8_t space[KISS_MAX_PACKET_LEN];
    static AX25Body body{};
    config.bt_mode = mode;
    port.output = "";
    mirrorToBluetooth(space, body, "N0CALL>APRS:x", hasTnc2);
    return port.output;
}

int main()
{
    const std::string kiss("\xC0\0\0\xC0", 4);
#ifndef CONFIG_IDF_TARGET_ESP32
    // Nobody is connected: nothing is read and nothing written.
    receive(1, "N0CALL>APRS:x");
    config.bt_master = true;
    assert(sent.empty() && !port.input.empty() && mirror(1).empty() && mirror(2).empty());
    config.bt_master = false;
    nus.peer = true;
#endif
    receive(1, "N0CALL>APRS:x\r\n");
    assert(sent == "N0CALL>APRS:x\r\n" && sentTo == (RF_CHANNEL | INET_CHANNEL) && command.empty());
    receive(2, kiss);
    assert(frame == kiss && sent.empty() && port.input.empty());
    receive(0, "x");
    assert(sent.empty() && frame.empty() && command.empty() && port.input == "x");

    // One line at a time, and without an answer nothing is written.
    answer = "OK";
    config.at_cmd_bluetooth = false;
    receive(3, "AT+SF=12\r\nAT");
    assert(command.empty() && port.output.empty() && port.input == "AT");
    config.at_cmd_bluetooth = true;
    receive(3, "AT+SF=12\r\nAT");
    assert(command == "AT+SF=12" && source == AtSource::Bluetooth && port.output == "OK\r\n" && port.input == "AT");
#ifdef CONFIG_IDF_TARGET_ESP32
    assert(limit == atReplyLimit);
#else
    assert(limit == 0); // No server.
    NimBLEServer server{{247, 100, 512}};
    NimBLEDevice::server = &server;
    receive(3, "AT\n");
    assert(limit == 97); // The smallest peer, without the header of a notification
    server.mtus = {2};
    receive(3, "AT\n");
    assert(limit == 0);
#endif
    answer = "";
    receive(3, "AT\n");
    assert(command == "AT" && port.output.empty());

    assert(mirror(1).empty()); // Bluetooth is off.
    config.bt_master = true;
    for (int mode : {1, 3})
        assert(mirror(mode) == "N0CALL>APRS:x" && mirror(mode, false).empty());
    assert(mirror(2, false) == std::string("\xC0\0", 2) && mirror(0).empty());
    std::puts("Bluetooth: modes, replies and mirrored frames passed");
}
