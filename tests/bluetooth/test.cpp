#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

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
#include <nvs.h>
#include <sys/wait.h>
#include <unistd.h>
#include "config_persistence.h"
static MockNus nus;
MockNus &NuSerial = nus;
static MockSerial &port = nus;
#endif

Configuration config{};
bool settingsHeld = false;
#ifndef CONFIG_IDF_TARGET_ESP32
static bool settingsAvailable = true;
fw::settings::Read::Read() : held(settingsAvailable) { settingsHeld = held; }
fw::settings::Read::~Read() { settingsHeld = false; }
#endif
void (*onLineEnd)() = nullptr;
void (*onReadByte)() = nullptr;
void (*onWriteBytes)() = nullptr;
MockSerial Serial0, Serial1;
static uint32_t clockMs;
static unsigned clockReads;
unsigned long millis()
{
    if (++clockReads > 100)
        ++clockMs; // Lets code that waits for the time come to an end.
    return clockMs;
}
void mockLog(const char *, ...) {}
static unsigned waits, freedPerWait;
void vTaskDelay(unsigned long)
{
    ++waits;
#ifndef CONFIG_IDF_TARGET_ESP32
    nus.room += freedPerWait;
#endif
}
// ESP32's C library supplies these on the device.
extern "C" char *ltoa(long, char *, int);
extern "C" char *ultoa(unsigned long, char *, int);
extern "C" char *itoa(int value, char *out, int base) { return ltoa(value, out, base); }
extern "C" char *utoa(unsigned int value, char *out, int base) { return ultoa(value, out, base); }

static std::string command, answer;
static unsigned received;
static std::vector<std::string> sent;
static uint8_t sentTo;
static size_t limit, kissBytes = 2;
static AtSource source;
uint8_t fw::aprs::igateChannels() { return RF_CHANNEL | INET_CHANNEL; }
bool pkgTxPush(const char *info, size_t length, int, uint8_t channels, const DigiKey *)
{
    sent.emplace_back(info, length);
    sentTo = channels;
    return true;
}
void aprs_msg_callback(const AX25FrameView &) { ++received; }
// The parser is the real one, the frame to the phone is not.
size_t kiss_wrapper(uint8_t (&out)[KISS_MAX_PACKET_LEN], const AX25Body &)
{
    for (size_t i = 0; i < kissBytes; ++i)
        out[i] = i == 0 ? FEND : i - 1;
    return kissBytes;
}
String handleATCommand(String cmd, AtSource from, size_t replyLimit)
{
    command = cmd.c_str();
    source = from;
    limit = replyLimit;
    return answer.c_str();
}

using Lines = std::vector<std::string>;

// One pass of taskAPRS, which must not wait for the port.
static void pass()
{
    clockReads = 0;
    serviceBluetooth();
    assert(clockReads <= 100 && "taskAPRS waits in serviceBluetooth");
}

static void receive(int mode, const std::string &bytes)
{
    config.bt_mode = mode;
    port.input = bytes;
    port.output = command = "";
    received = 0;
    sent.clear();
    limit = 0;
    pass();
}

// More bytes of the same connection, after a while.
static void more(const std::string &bytes, uint32_t after = 0)
{
    clockMs += after;
    port.input += bytes;
    pass();
}

// Forgets the line that an earlier case left behind.
static void restart()
{
    receive(0, "");
    receive(1, "");
}

static void atLines()
{
    config.at_cmd_bluetooth = true;
    clockMs = UINT32_MAX - 100;
    receive(3, "AT+SF=");
    assert(command.empty());
    more("12\r", 999);
    assert(command == "AT+SF=12");

    // CR, LF or both end a command at once, and an empty line runs nothing.
    for (const char *end : {"\r", "\n", "\r\n"})
    {
        receive(3, std::string("AT+A") + end);
        assert(command == "AT+A");
    }
    receive(3, "\r\n\r\nAT\r");
    assert(command == "AT");

    // Without an end the command runs after a second of silence, as some apps send it.
    receive(3, "AT+SF=1");
    more("", 999);
    assert(command.empty());
    more("", 1);
    assert(command == "AT+SF=1");
    more("AT\n");
    assert(command == "AT");

    // Frequent fragments cannot keep a command open indefinitely.
    receive(3, "AT");
    for (int i = 0; i < 6; ++i)
        more("x", 900);
    more("\n");
    assert(command.empty());

    const std::string full = "AT" + std::string(510, 'x');
    receive(3, full + "\r\n");
    assert(command == full);
    receive(3, full + "y\n");
    assert(command.empty());
    receive(3, std::string(3000, 'x') + "AT\n");
    assert(port.input.size() == 3003 - 1024);
    pass();
    pass();
    assert(port.input.empty() && command.empty());
    more("AT\n");
    assert(command == "AT");
    receive(3, std::string("AT\0abc\n", 7));
    assert(command.empty());

    receive(3, "AT+");
    config.at_cmd_bluetooth = false;
    pass();
    config.at_cmd_bluetooth = true;
    more("AT\n");
    assert(command.empty());
    receive(3, "AT+");
    receive(0, "");
    receive(3, "AT\n");
    assert(command == "AT");
#ifndef CONFIG_IDF_TARGET_ESP32
    receive(3, "AT+MSG=foo");
    nus.changeSession(true);
    more("", 5000);
    more("AT\r");
    assert(command.empty());
    more("\nAT\n");
    assert(command == "AT");
    // Even the start of the line may have been lost.
    nus.changeSession(true);
    receive(3, "AT\n");
    assert(command.empty());
    nus.changeSession(true);
    more("discard");
    nus.changeSession(false);
    more("AT\n");
    assert(command == "AT");

    receive(3, "AT+");
    ++nus.session;
    more("AT\n");
    assert(command == "AT");
    onReadByte = [] {
        ++nus.session;
        port.input = "AT\n";
    };
    receive(3, "AT+SF=12\n");
    assert(command.empty() && port.input == "AT\n");
    pass();
    assert(command == "AT" && port.input.empty());
    onLineEnd = [] { ++nus.session; };
    receive(3, "AT\n");
    assert(command.empty());
    more("AT\n");
    assert(command == "AT");
#endif
}

static void tncLines()
{
    const std::string a = "N0CALL>APRS:a", b = "N0CALL-7>APRS,WIDE1-1:b";

    // CR or LF ends a line at once, and empty lines are skipped.
    for (const char *end : {"\r", "\n", "\r\n", "\n\r"})
    {
        restart();
        receive(1, a + end);
        assert(sent == Lines{a} && sentTo == (RF_CHANNEL | INET_CHANNEL));
    }
    receive(1, "\r\n\n\r" + a + "\n\r" + b + "\r\n\r\n");
    assert((sent == Lines{a, b}) && port.input.empty());

    // A line may come in several writes.
    receive(1, "N0CALL>AP");
    assert(sent.empty() && port.input.empty());
    more("RS:", 999);
    more("a\n", 999);
    assert(sent == Lines{a});

    // Without a terminator the line ends after a second of silence, also across the wrap.
    for (uint32_t start : {uint32_t(5000), UINT32_MAX - 400})
    {
        restart();
        clockMs = start;
        receive(1, a);
        more("", 999);
        assert(sent.empty());
        more("", 1);
        assert(sent == Lines{a});
        more("", 5000);
        assert(sent == Lines{a});
        more(b + "\n");
        assert((sent == Lines{a, b}));
    }

    // Only a line with a TNC2 header, whichever way it ended.
    for (const std::string &bad : {std::string("hello"), std::string("x>y"), std::string("AB>APRS:x"),
                                   std::string("\xC0\0N0CALL>APRS:x\xC0", 17), std::string("\xC0\0\x82\xA0>:\xC0", 7)})
        for (const char *end : {"\n", ""})
        {
            receive(1, bad + end);
            more("", 1000);
            assert(sent.empty());
        }

    // A line that does not fit is dropped whole, also the rest that comes later.
    receive(1, "N0CALL>APRS:" + std::string(400, 'x'));
    more("N0CALL>APRS:rest\n" + b + "\n", 500);
    assert(sent == Lines{b});
    receive(1, "N0CALL>APRS:" + std::string(400, 'x'));
    more("", 1000); // Silence ends the long line like any other.
    assert(sent.empty());
    more(a + "\n");
    assert(sent == Lines{a});

    // A pass takes a bounded number of bytes and leaves the rest for the next one.
    std::string many;
    while (many.size() < 3000)
        many += a + "\n";
    const size_t all = many.size() / (a.size() + 1);
    receive(1, many);
    assert(many.size() - port.input.size() == 1024);
    pass();
    pass();
    assert(port.input.empty() && sent.size() == all);

    // Another mode or Bluetooth switched off forgets what was collected.
    receive(1, "N0CALL>APRS:old");
    receive(2, "");
    receive(1, a + "\n");
    assert(sent == Lines{a});
    receive(1, "N0CALL>APRS:old");
    config.bt_master = false;
    more("er\n");
    assert(sent.empty() && port.input.empty());
    config.bt_master = true;
    more(a + "\n");
    assert(sent == Lines{a});

#ifndef CONFIG_IDF_TARGET_ESP32
    // A valid header in the lost line's suffix does not start a packet.
    receive(1, "N0CALL>APRS:old");
    nus.changeSession(true);
    more("", 5000);
    more(a);
    more("", 5000);
    assert(sent.empty());
    more("\r" + b + "\n");
    assert(sent == Lines{b});
    nus.changeSession(true);
    more("suffix");
    nus.changeSession(false);
    receive(1, a + "\n");
    assert(sent == Lines{a});

    // A reconnect between reads must leave the new line for a fresh parser.
    receive(1, "N0CALL>APRS:old");
    onReadByte = [] {
        ++nus.session;
        port.input = "N0CALL>APRS:a\n";
    };
    more("x");
    assert(sent.empty() && port.input == a + "\n");
    pass();
    assert(sent == Lines{a} && port.input.empty());

    // The peer can leave just after the terminator was consumed.
    onLineEnd = [] { ++nus.session; };
    receive(1, b + "\n");
    assert(sent.empty());
    more("", 1000);
    assert(sent.empty());

    // Nothing of one connection reaches the next.
    receive(1, "N0CALL>APRS:old");
    nus.peer = false;
    more("er\nN0CALL>APRS:unread\n");
    assert(sent.empty() && port.input.empty());
    more("", 5000);
    assert(sent.empty());
    nus.peer = true;
    more(a + "\n");
    assert(sent == Lines{a});
#endif
}

// A frame of an app goes on air like a line of the TNC2 mode, and not to what was received.
static void kissFrames()
{
    auto frame = [](std::string info) {
        // N0CALL-7>APRS,WIDE1-1
        std::string wire("\xC0\x00\x82\xA0\xA4\xA6\x40\x40\x60\x9C\x60\x86\x82\x98\x98\x6E"
                         "\xAE\x92\x88\x8A\x62\x40\x63\x03\xF0", 25);
        for (const char c : info)
            wire += c == '\xC0' ? std::string("\xDB\xDC") : c == '\xDB' ? std::string("\xDB\xDD") : std::string(1, c);
        return wire + '\xC0';
    };
    const std::string head = "N0CALL-7>APRS,WIDE1-1:";

    receive(2, frame(">hello"));
    assert(sent == Lines{head + ">hello"} && sentTo == (RF_CHANNEL | INET_CHANNEL));
    assert(!received && port.input.empty() && port.output.empty());
    receive(2, frame(">first") + frame(">second"));
    assert((sent == Lines{head + ">first", head + ">second"}));
    receive(2, frame(">\xDB\xC0 bytes"));
    assert(sent == Lines{head + ">\xDB\xC0 bytes"});

    // In several writes, and nothing of one frame is left for the next.
    const std::string whole = frame(">a longer text of the app");
    receive(2, whole.substr(0, 20));
    assert(sent.empty());
    more(whole.substr(20));
    assert(sent == Lines{head + ">a longer text of the app"});
    receive(2, frame(">short"));
    assert(sent == Lines{head + ">short"});

#ifndef CONFIG_IDF_TARGET_ESP32
    receive(2, whole.substr(0, whole.size() - 3));
    nus.changeSession(true);
    more(whole.substr(whole.size() - 3));
    assert(sent.empty());
    more(frame(">intact"));
    assert(sent == Lines{head + ">intact"});
    nus.changeSession(false);

    // The first FEND of the new peer must not close an old frame.
    static const std::string fresh = frame(">new");
    receive(2, whole.substr(0, whole.size() - 3));
    onReadByte = [] {
        ++nus.session;
        port.input = fresh;
    };
    more(whole.substr(whole.size() - 3));
    assert(sent.empty() && port.input == fresh);
    pass();
    assert(sent == Lines{head + ">new"} && port.input.empty());

    receive(2, whole.substr(0, whole.size() - 1));
    onReadByte = [] { ++nus.session; };
    more(whole.substr(whole.size() - 1));
    assert(sent.empty());
    more(fresh);
    assert(sent == Lines{head + ">new"});
#endif

    // The next frame overwrites the parser buffer during the same pass.
    const std::string longest = ">" + std::string(AX25_MAX_INFO_LEN - 1, 'x');
    receive(2, frame(longest) + frame(">B"));
    assert((sent == Lines{head + longest, head + ">B"}));

    // Short information, as a line in the TNC2 mode.
    receive(2, frame(">QRV") + frame(">"));
    assert((sent == Lines{head + ">QRV", head + ">"}));

    // No frame, no information, and a NUL that would cut the line for the queue.
    receive(2, std::string("\xC0\x00\x00\xC0", 4) + std::string("\xC0\x01\x20\xC0", 4) + frame(""));
    assert(sent.empty() && !received);
    receive(2, frame(std::string(">text\0more", 10)));
    assert(sent == Lines{head + ">text"});
}

static std::string mirror(int mode, bool hasTnc2 = true, const std::string &tnc2 = "N0CALL>APRS:x")
{
    static uint8_t space[KISS_MAX_PACKET_LEN];
    static AX25Body body{};
    config.bt_mode = mode;
    port.output = "";
    mirrorToBluetooth(space, body, tnc2.c_str(), hasTnc2);
    return port.output;
}

#ifndef CONFIG_IDF_TARGET_ESP32
// What a phone gets when a notification holds less than a line, and when the stack is full.
static void sentInParts(NimBLEServer &server)
{
    const std::string line = "N0CALL-7>APRS,WIDE1-1:" + std::string(60, 'x');
    auto within = [](size_t most) {
        for (const std::string &part : nus.parts)
            assert(!part.empty() && part.size() <= most);
        nus.parts.clear();
    };

    // Parts that one notification delivers to every peer, in order.
    server.mtus = {247, 23};
    nus.parts.clear();
    assert(mirror(1, true, line) == line + "\n" && !waits);
    within(20);
    kissBytes = 100;
    const std::string frame = mirror(2);
    assert(frame.size() == 100 && frame.front() == char(FEND) && frame.back() == 98);
    within(20);
    server.mtus = {247};
    assert(mirror(1, true, line) == line + "\n" && nus.parts.size() <= 2);
    within(244);

    // A full stack is waited for.
    server.mtus = {23};
    nus.room = 1;
    freedPerWait = 1;
    assert(mirror(1, true, line) == line + "\n" && waits);
    within(20);

    // Not for long: the rest of the line is given up, and the next starts on its own.
    for (int mode : {1, 3})
    {
        nus.room = 2;
        freedPerWait = 0;
        waits = 0;
        assert(mirror(mode, true, line) == line.substr(0, 40) && waits == 10);
        waits = 0;
        assert(mirror(mode, true, line).empty() && waits == 10); // Not joined to the cut one.
        nus.room = ~0u;
        assert(mirror(mode, true, line) == "\n" + line + "\n");
        assert(mirror(mode, true, line) == line + "\n");
    }

    // The waits are for the whole line, not for each of its parts.
    nus.room = 0;
    freedPerWait = 1;
    waits = 0;
    kissBytes = 400;
    assert(mirror(2).size() == 200 && waits == 10);
    nus.room = ~0u;
    kissBytes = 2;
    assert(mirror(2) == std::string("\xC0\0", 2)); // A frame starts with its own mark.

    // A new connection owes nothing.
    nus.room = 1;
    freedPerWait = 0;
    mirror(1, true, line);
    nus.room = ~0u;
    nus.peer = false;
    serviceBluetooth();
    nus.peer = true;
    assert(mirror(1, true, line) == line + "\n");
}
#endif

#ifndef CONFIG_IDF_TARGET_ESP32
static void pairingEnds(int status)
{
    ble_gap_event event{BLE_GAP_EVENT_ENC_CHANGE, {status}};
    NimBLEDevice::gap(&event, nullptr);
}
static const int wrongPin = BLE_HS_SM_US_ERR(BLE_SM_ERR_CONFIRM_MISMATCH);

// One run of the device from its start with this PIN. Only the flash stays for the next one.
template <typename Run> static void deviceRun(uint32_t pin, Run run)
{
    int pipes[2];
    assert(!pipe(pipes));
    const pid_t child = fork();
    assert(child >= 0);
    if (!child)
    {
        config.bt_master = true;
        config.bt_pin = pin;
        bluetooth_init();
        run();
        const auto entry = nvsFlash.saved.begin();
        if (entry != nvsFlash.saved.end())
        {
            const std::string all = entry->first + '=' + entry->second;
            assert(write(pipes[1], all.data(), all.size()) == ssize_t(all.size()));
        }
        _exit(0);
    }
    close(pipes[1]);
    char bytes[100];
    const ssize_t size = read(pipes[0], bytes, sizeof(bytes));
    close(pipes[0]);
    int status;
    assert(waitpid(child, &status, 0) == child && status == 0);
    nvsFlash.saved.clear();
    const std::string all(bytes, size > 0 ? size : 0);
    if (const size_t mark = all.find('='); mark != std::string::npos)
        nvsFlash.saved[all.substr(0, mark)] = all.substr(mark + 1);
}

// Wrong PINs and the phones of an old PIN over restarts.
static void pinOverRestarts()
{
    const auto open = [](uint32_t pin) { return NimBLEDevice::passkey == pin; };
    // Without a record nobody knows which PIN the bonds are of.
    deviceRun(123456, [&] {
        assert(open(123456) && NimBLEDevice::bondsDeleted == 1);
        for (int i = 0; i < 3; ++i)
            pairingEnds(wrongPin);
        // The network task starts again after a light sleep, which forgives nothing.
        bluetooth_init();
        assert(nus.starts == 1 && NimBLEDevice::bondsDeleted == 1 && open(123456));
        pairingEnds(wrongPin);
        assert(open(123456));
    });
    // The fifth, after a restart.
    deviceRun(123456, [&] {
        assert(open(123456) && !NimBLEDevice::bondsDeleted);
        pairingEnds(wrongPin);
        assert(!open(123456));
        const int commits = nvsFlash.commits;
        for (int i = 0; i < 50; ++i)
            pairingEnds(wrongPin);
        assert(nvsFlash.commits == commits); // Nobody wears the flash out.
    });
    deviceRun(123456, [&] {
        assert(!open(123456) && nus.protectedService && !NimBLEDevice::bondsDeleted);
        bluetooth_init();
        assert(!open(123456));
    });
    // Changed while Bluetooth was off or by a settings file.
    deviceRun(654321, [&] { assert(open(654321) && NimBLEDevice::bondsDeleted == 1); });
    deviceRun(654321, [&] { assert(open(654321) && !NimBLEDevice::bondsDeleted); });
    deviceRun(0, [&] { assert(!nus.protectedService && NimBLEDevice::bondsDeleted == 1); });
    // Bonds that could not be deleted are tried again at the next start.
    NimBLEDevice::bondsDeletable = false;
    deviceRun(654321, [&] { assert(NimBLEDevice::bondsDeleted == 1); });
    NimBLEDevice::bondsDeletable = true;
    deviceRun(654321, [&] { assert(NimBLEDevice::bondsDeleted == 1); });
    deviceRun(654321, [&] { assert(!NimBLEDevice::bondsDeleted); });
    // A change at run time holds for the next start too.
    deviceRun(654321, [&] {
        config.bt_pin = 111111;
        serviceBluetooth();
        assert(open(111111) && NimBLEDevice::bondsDeleted == 1);
        pairingEnds(wrongPin);
    });
    deviceRun(111111, [&] {
        assert(open(111111) && !NimBLEDevice::bondsDeleted);
        for (int i = 0; i < 4; ++i)
            pairingEnds(wrongPin);
        assert(!open(111111));
    });
    // Flash that does not work still leaves the limit of this run.
    nvsFlash.saved.clear();
    nvsFlash.broken = true;
    deviceRun(123456, [&] {
        for (int i = 0; i < 5; ++i)
            pairingEnds(wrongPin);
        assert(!open(123456));
    });
    nvsFlash.broken = false;
}

// A new process starts each case with a fresh stack, as in deviceRun().
static void failedStart(bool partialServer)
{
    const pid_t child = fork();
    assert(child >= 0);
    if (!child)
    {
        config.bt_master = true;
        NimBLEDevice::initOk = partialServer;
        NimBLEDevice::gapOk = !partialServer;
        assert(!bluetooth_init());
        auto *first = NimBLEDevice::server;
        assert(NimBLEDevice::initCalls == 1 && NimBLEDevice::gapCalls == unsigned(partialServer));
        assert(partialServer ? first && !first->callbacks && !first->present : !first);
        assert(!nus.starts && !NimBLEDevice::gap && !NimBLEDevice::advertising);
        serviceBluetooth();
        assert(!NimBLEDevice::powerCalls && !NimBLEDevice::bondsDeleted);
        NimBLEDevice::initOk = NimBLEDevice::gapOk = true;
        assert(bluetooth_init() && bluetooth_init());
        assert(NimBLEDevice::initCalls == 2 && nus.starts == 1 && NimBLEDevice::gap);
        assert(!first || first == NimBLEDevice::server);
        assert(NimBLEDevice::server->callbacks && NimBLEDevice::advertising);
        _exit(0);
    }
    int status;
    assert(waitpid(child, &status, 0) == child && status == 0);
}

static void failedAdvertising(bool changePin)
{
    const pid_t child = fork();
    assert(child >= 0);
    if (!child)
    {
        config.bt_master = true;
        config.bt_pin = 0;
        nus.advertiseOk = false;
        assert(!bluetooth_init());
        assert(nus.starts == 1 && nus.attempts == 1 && !NimBLEDevice::advertising);
        if (changePin)
            config.bt_pin = 123456;
        clockMs += 5000;
        serviceBluetooth(); // No ownership transfer yet.
        assert(nus.attempts == 1);
        nus.advertiseOk = true;
        assert(bluetooth_init() && bluetooth_init());
        assert(nus.attempts == 2 && NimBLEDevice::advertising);
        assert(NimBLEDevice::initCalls == 1 && NimBLEDevice::gapCalls == 1);
        assert(nus.starts == (changePin ? 2 : 1) && nus.protectedService == changePin);

        // After the handoff taskAPRS retries a failed reopen by itself.
        clockMs = UINT32_MAX - 100;
        config.bt_pin = 654321;
        nus.advertiseOk = false;
        serviceBluetooth();
        assert(nus.attempts == 3 && !NimBLEDevice::advertising);
        const int starts = nus.starts;
        const int deleted = NimBLEDevice::bondsDeleted;
        nus.advertiseOk = true;
        clockMs += 4999;
        serviceBluetooth();
        assert(nus.attempts == 3);
        ++clockMs;
        serviceBluetooth();
        assert(nus.attempts == 4 && NimBLEDevice::advertising);
        assert(nus.starts == starts && NimBLEDevice::bondsDeleted == deleted);
        _exit(0);
    }
    int status;
    assert(waitpid(child, &status, 0) == child && status == 0);
}

static void failedGatt()
{
    const pid_t child = fork();
    assert(child >= 0);
    if (!child)
    {
        config.bt_master = true;
        config.bt_pin = 0;
        clockMs = UINT32_MAX - 100;
        gatt.failRegister = true;
        assert(!bluetooth_init());
        assert(nus.registrationPending() && gatt.registrations == 1 && !nus.attempts);
        for (unsigned attempt = 2; attempt <= 4; ++attempt)
        {
            clockMs += 4999;
            assert(!bluetooth_init() && gatt.registrations == attempt - 1);
            ++clockMs;
            assert(!bluetooth_init() && gatt.registrations == attempt);
            assert(gatt.reserved == 1 && nus.starts == 1 && !nus.attempts);
        }
        gatt.failRegister = false;
        clockMs += 5000;
        assert(bluetooth_init() && gatt.reserved == 1 && nus.attempts == 1);

        // A failed GAP start keeps its registration. A second edit must
        // back off even if the failure is now in the removal restart.
        config.bt_pin = 123456;
        nus.advertiseOk = false;
        pass();
        assert(nus.advertisingPending() && !nus.registrationPending());
        config.bt_pin = 654321;
        nus.advertiseOk = true;
        gatt.failRemove = true;
        const unsigned removals = gatt.removals;
        clockMs += 4999;
        pass();
        assert(gatt.removals == removals);
        ++clockMs;
        for (int i = 0; i < 100; ++i)
            pass();
        assert(gatt.removals == removals + 1 && !NimBLEDevice::advertising);

        // The new service fails registration, then is superseded as well.
        gatt.failRemove = false;
        gatt.failRegister = true;
        clockMs += 5000;
        pass();
        assert(nus.registrationPending() && gatt.reserved == 1);
        config.bt_pin = 111111;
        const unsigned registrations = gatt.registrations;
        const unsigned resets = gatt.resets;
        NimBLEDevice::server->mtus = {23};
        clockMs += 5000;
        pass();
        assert(gatt.resets == resets && gatt.reserved == 1);
        NimBLEDevice::server->mtus.clear();
        gatt.busy = true;
        clockMs += 5000;
        pass();
        assert(gatt.resets == resets + 1 && gatt.reserved == 1);
        gatt.busy = false;
        clockMs += 4999;
        pass();
        assert(gatt.registrations == registrations);
        ++clockMs;
        for (int i = 0; i < 100; ++i)
            pass();
        assert(gatt.registrations == registrations + 1 && gatt.reserved == 1);
        assert(nus.attempts == 2 && !NimBLEDevice::advertising);

        gatt.failRegister = false;
        clockMs += 5000;
        pass();
        assert(nus.attempts == 3 && gatt.reserved == 1);
        assert(NimBLEDevice::advertising && NimBLEDevice::passkey == 111111);
        _exit(0);
    }
    int status;
    assert(waitpid(child, &status, 0) == child && status == 0);
}

// A PIN asks a phone to pair, and sizes what is sent by the phones that have paired.
static void pairing()
{
    config.bt_master = true;
    config.bt_pin = 0;
    bluetooth_init();
    NimBLEServer &server = *NimBLEDevice::createServer();
    assert(NimBLEDevice::getAdvertising()->name == "in the scan response");
    assert(nus.starts == 1 && !nus.protectedService && !NimBLEDevice::secured);
    NimBLEConnInfo phone{7};
    server.callbacks->onConnect(&server, phone);
    assert(NimBLEDevice::securityAsked.empty());

    // A PIN that is set while a phone is connected holds at once: the phone has to leave.
    server.mtus = {23};
    config.bt_pin = 123456;
    serviceBluetooth();
    assert(nus.disconnects == 1 && nus.starts == 1 && !NimBLEDevice::advertising && !server.advertiseAgain);
    // Back to the old one meanwhile: the service must not stay closed.
    config.bt_pin = 0;
    server.mtus.clear();
    settingsAvailable = false;
    serviceBluetooth();
    assert(nus.starts == 1); // Not during an edit.
    settingsAvailable = true;
    serviceBluetooth();
    assert(nus.starts == 2 && !nus.protectedService && NimBLEDevice::advertising);
    config.bt_pin = 123456;
    serviceBluetooth();
    assert(nus.starts == 3 && nus.protectedService && NimBLEDevice::secured && NimBLEDevice::passkey == 123456);
    const int deleted = NimBLEDevice::bondsDeleted;
    serviceBluetooth();
    assert(nus.starts == 3 && NimBLEDevice::bondsDeleted == deleted);
    server.callbacks->onConnect(&server, phone);
    assert((NimBLEDevice::securityAsked == std::vector<uint16_t>{7}));

    // Only a wrong PIN counts, not a pairing that ends in another way.
    const auto ends = pairingEnds;
    const int wrong = wrongPin;
    for (int i = 0; i < 20; ++i)
        ends(i % 2 ? 0 : 13);
    for (int i = 0; i < 4; ++i)
        ends(wrong);
    assert(NimBLEDevice::passkey == 123456);
    ends(wrong);
    assert(NimBLEDevice::passkey != 123456 && NimBLEDevice::passkey < 1000000);
    // A new PIN opens the pairing again, and the phones of the old one have to pair again.
    config.bt_pin = 654321;
    serviceBluetooth();
    assert(nus.starts == 4 && NimBLEDevice::passkey == 654321 && NimBLEDevice::bondsDeleted == deleted + 1);
    ends(wrong);
    assert(NimBLEDevice::passkey == 654321);

    // The table of the stack does not grow with the changes.
    for (int i = 0; i < 10; ++i)
    {
        config.bt_pin = i % 2 ? 654321 : 0;
        serviceBluetooth();
    }
    assert(nus.starts == 14 && gatt.reserved <= 1);

    // The power reaches the stack at once, and only when it changes.
    const int calls = NimBLEDevice::powerCalls;
    config.bt_power = -6;
    serviceBluetooth();
    serviceBluetooth();
    assert(NimBLEDevice::power == -6 && NimBLEDevice::powerCalls == calls + 1);
    config.bt_power = 100;
    serviceBluetooth();
    assert(NimBLEDevice::power == 9);

    // A peer that has not paired does not shorten what the others get.
    const std::string line = "N0CALL-7>APRS,WIDE1-1:" + std::string(60, 'x');
    nus.peer = true;
    server.mtus = {23, 247};
    server.paired = {false, true};
    config.at_cmd_bluetooth = true;
    receive(3, "AT\n");
    assert(limit == 244);
    nus.parts.clear();
    assert(mirror(1, true, line) == line + "\n" && nus.parts.size() == 2);
    server.paired = {true, true};
    receive(3, "AT\n");
    assert(limit == 20);

    server.mtus.clear();
    server.paired.clear();
    nus.peer = false;
    nus.parts.clear();
    nus.output.clear();
    NordicUARTService::requireAuthentication = false;
    config.bt_pin = 0;
    serviceBluetooth();
    NimBLEDevice::server = nullptr;
    config.at_cmd_bluetooth = false;
    config.bt_mode = 0;
    serviceBluetooth();
}
#endif

int main()
{
#ifndef CONFIG_IDF_TARGET_ESP32
    failedStart(false);
    failedStart(true);
    failedAdvertising(false);
    failedAdvertising(true);
    failedGatt();
    pinOverRestarts();
    pairing();
    // Nobody is connected: nothing is taken and nothing written.
    config.bt_master = true;
    receive(1, "N0CALL>APRS:x\n");
    assert(sent.empty() && port.input.empty() && mirror(1).empty() && mirror(2).empty());
    nus.peer = true;
#endif
    config.bt_master = true;
    tncLines();
    kissFrames();
    // No mode reads in these, and bytes left in the port would hang the next write.
    for (int mode : {0, 4, 255})
    {
        receive(mode, std::string(3000, 'x'));
        assert(port.input.size() == 3000 - 1024); // Bounded in each pass.
        pass();
        pass();
        assert(sent.empty() && !received && command.empty() && port.input.empty());
    }
    receive(0, "N0CALL>APRS:x\n");
    receive(1, "");
    more("", 1000);
    assert(sent.empty()); // Nothing of it is left for the mode that comes next.

    atLines();
    // One line at a time, and without an answer nothing is written.
    answer = "OK";
    config.at_cmd_bluetooth = false;
    receive(3, "AT+SF=12\r\nAT");
    assert(command.empty() && port.output.empty() && port.input == "\nAT"); // The LF waits, and runs nothing.
    config.at_cmd_bluetooth = true;
    receive(3, "AT+SF=12\r\nAT");
    assert(command == "AT+SF=12" && source == AtSource::Bluetooth && port.output == "OK\r\n" && port.input == "\nAT");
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

    config.bt_master = false;
    assert(mirror(1).empty()); // Bluetooth is off.
    config.bt_master = true;
#ifndef CONFIG_IDF_TARGET_ESP32
    server.mtus = {247};
#endif
    for (int mode : {1, 3}) // A line ends with LF, which an app waits for.
        assert(mirror(mode) == "N0CALL>APRS:x\n" && mirror(mode, false).empty());
    assert(mirror(2, false) == std::string("\xC0\0", 2) && mirror(0).empty());
#ifndef CONFIG_IDF_TARGET_ESP32
    sentInParts(server);
#endif
    std::puts("Bluetooth: modes, replies and mirrored frames passed");
}
