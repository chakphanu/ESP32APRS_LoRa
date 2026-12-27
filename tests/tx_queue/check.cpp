// Host-only tests. No GPIO, radio or network access.
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "aprs/tx_internal.h"
#include "app/statistics.h"
#include "config.h"
#include "network/aprs_is.h"
#include "radio/setup.h"
#include "NetworkUdp.h"
#include "LibAPRSesp.h"

uint16_t txLostInSleep;

// The settings of a radio are on their way into its chip.
static bool settingUp[2] = {};
static bool settingsHeld = false;
static bool misfit = false; // RF1 waits for settings that fit.
bool fw::radio::setupHeld(uint8_t channel) { return channel == 1 && misfit; }
fw::settings::Edit::Edit(bool) : locked_(!settingsHeld) { settingsHeld = true; }
fw::settings::Edit::~Edit() { settingsHeld = false; }
fw::radio::SameSettings::SameSettings(uint8_t channel) : same_(read_ && !settingUp[channel - 1]) {}

#ifdef RF2
#include "rf2.inc"
static bool tx2IsPending() { return tx2Snapshot().slot == Tx2Slot::Full; }
void APRS_sendTNC2Pkt2(uint8_t *data, size_t len, uint32_t queuedMs)
{
    assert(settingsHeld && tx2Enqueue(data, len, queuedMs));
}
#endif

static std::atomic<uint32_t> tick{3000};
uint32_t millis() { return tick.load(); }
std::atomic<uint32_t> timeSleep{0};
std::atomic<bool> radioPollStarted{true};
std::atomic<bool> ax25_stateTx{false};
static bool rejectEncode;
static std::vector<std::string> rf;
static uint32_t rfQueuedMs;
static bool radioFailed[2] = {};
static bool resting = false; // Asleep: every radio is Off then.
volatile bool systemRebootPending = false;
std::atomic<bool> radiosHeld{false};
bool APRS_radioResting() { return resting; }
fw::radio::RadioStatus APRS_radioStatus(uint8_t channel)
{
    using fw::radio::LinkState;
    const bool failed = radioFailed[channel - 1];
    return {resting ? LinkState::Off : failed ? LinkState::Failed : LinkState::Listening, false, 0, failed};
}
bool APRS_txUnderWay(uint8_t channel)
{
#ifdef RF2
    if (channel == 2)
        return !radioFailed[1] && APRS_rf2TxBusy();
#endif
    return !radioFailed[0] && ax25_stateTx;
}
void APRS_sendTNC2Pkt(uint8_t *data, size_t len, uint32_t queuedMs)
{
    rfQueuedMs = queuedMs;
    assert(settingsHeld && !ax25_stateTx);
    if (!rejectEncode)
    {
        rf.emplace_back(reinterpret_cast<char *>(data), len);
        ax25_stateTx = true;
    }
}

static Socket aprsClient;
extern NetworkUDP aprsUDP;
bool aprsUplinkActive() { return aprsClient.connected(); }
bool aprsWriteLine(const char *data, size_t length) { return aprsClient.writeLine(data, length); }
statusType status;
Configuration config;
static txQueueType slots[PKGTXSIZE]{};

static const std::string line = "HS5TQA-1>APRS-2,WIDE1-1:>On air";
static bool push(const std::string &text, uint8_t dest = RF_CHANNEL,
                 int delay = 0, const DigiKey *key = nullptr)
{
    return pkgTxPush(text.c_str(), text.size(), delay, dest, key);
}

static void finish(bool success = true)
{
    assert(ax25_stateTx);
    aprs_tx_callback(success);
    ax25_stateTx = false;
}

static void pollAfter(uint32_t ms = 4000)
{
    tick += ms;
    pkgTxSend();
}

static void testQueue()
{
    assert(txIdle() && !push(line, 0) && !push("no header"));
    std::string maxFrame = "HS5TQA-1>APRS-2,WIDE1-1,WIDE2-2,TEST01-1,TEST02-2,TEST03-3:>Queue capacity ";
    maxFrame.resize(298, 'A');
    maxFrame += 'Z';
    assert(maxFrame.size() == 299);
    assert(maxFrame.size() - maxFrame.find(':') - 1 <= AX25_MAX_INFO_LEN);
    assert(!push(maxFrame + "B") && txIdle());

    // Free slots may contain old bytes, including the final terminator position.
    for (auto &slot : slots)
        memset(slot.Info, 'X', sizeof(slot.Info));
    {
        std::string input = maxFrame;
        assert(push(input));
        input.back() = 'B';
    }
    unsigned queued = 0;
    for (const auto &slot : slots)
    {
        if (!slot.Channel)
            continue;
        ++queued;
        assert(slot.Channel == RF_CHANNEL && slot.length == maxFrame.size());
        assert(!memcmp(slot.Info, maxFrame.data(), maxFrame.size()));
        assert(slot.Info[maxFrame.size()] == '\0');
    }
    assert(queued == 1);

    config.trk_en = true;
    pollAfter();
    assert(rf.size() == 1 && rf.front() == maxFrame);
    assert(timeSleep.load() == millis() + 5000);
    finish();
    assert(txIdle() && timeSleep.load() == millis() + 5000);
    config.trk_en = false;
    assert(txIdle() && push(line));
    pollAfter();
    assert(rf.size() == 2 && rf.back() == line);
    finish();
    assert(txIdle());
    rf.clear();
    tick += 3890;

    for (int i = 0; i < 11; ++i)
    {
        assert(push(line + std::to_string(i)));
        pollAfter(110);
        assert(rf.size() == size_t(i + 1) && !txIdle());
        finish();
        assert(txIdle());
        tick += 3890;
    }

    rf.clear();
    for (int i = 0; i < PKGTXSIZE; ++i)
        assert(push(line + std::to_string(i)));
    assert(!push(line));
    radioPollStarted = false;
    pollAfter();
    assert(rf.empty() && !ax25_stateTx && !push(line));
    radioPollStarted = true;
    pollAfter();
    assert(push(line + "new"));
    finish();
    for (int i = 0; i < PKGTXSIZE; ++i)
    {
        pollAfter();
        finish();
        assert(rf[i] == line + std::to_string(i));
    }
    assert(txIdle() && rf.back() == line + "new");

    rf.clear();
    assert(push(line));
    pollAfter(60001);
    assert(txIdle() && rf.empty());
    tick = UINT32_MAX - 20;
    assert(push(line, RF_CHANNEL, 50));
    pollAfter(30);
    assert(!txIdle() && rf.empty());
    pollAfter(21);
    assert(rf.size() == 1);
    finish();
}

static void testDigi()
{
    AX25Msg packet{};
    strcpy(packet.src.call, "HS5TQA");
    packet.src.ssid = 1;
    strcpy(packet.dst.call, "APRS");
    packet.dst.ssid = 2;
    packet.len = 7;
    memcpy(packet.info, ">On air", packet.len);
    const auto key = DigiKey::from(packet);
    auto heard = [](const AX25Msg &msg) { return suppressDigi(msg, DigiKey::from(msg)); };

    // A different destination, SSID or payload cannot cancel the queued copy.
    assert(push(line, RF_CHANNEL, 700, &key));
    auto other = packet;
    other.dst.ssid = 3;
    assert(!heard(other) && !txIdle());
    other = packet;
    strcpy(other.dst.call, "APRSX");
    assert(!heard(other) && !txIdle());
    other = packet;
    other.src.ssid = 0;
    assert(!heard(other) && !txIdle());
    other = packet;
    other.info[6] = 'x';
    assert(!heard(other) && !txIdle());
    other = packet;
    other.rpt_count = 1;
    strcpy(other.rpt_list[0].call, "RELAY");
    assert(!heard(other) && txIdle());

    // Local traffic is neither cancelled nor recorded as a Digi transmission.
    assert(push(line));
    assert(!heard(packet) && !txIdle());
    pollAfter();
    finish();
    assert(!heard(packet));

    rejectEncode = true;
    assert(push(line, RF_CHANNEL, 0, &key));
    pollAfter();
    assert(txIdle() && !heard(packet));
    rejectEncode = false;

    assert(push(line, RF_CHANNEL, 0, &key));
    pollAfter();
    assert(heard(packet) && !txIdle());
    finish(false);
    assert(!heard(packet) && txIdle());

    // Start the 30 second window on completion, even across clock rollover.
    tick = UINT32_MAX - 50000;
    assert(push(line, RF_CHANNEL, 0, &key));
    pollAfter();
    tick += 35000;
    assert(heard(packet) && !txIdle());
    finish();
    assert(txIdle() && heard(other));
    other.dst.ssid = 3;
    assert(!heard(other));
    tick += 29999;
    assert(heard(packet));
    tick += 1;
    assert(!heard(packet));
}

#ifdef RF2
static void dequeueSecondRadio(bool start)
{
    size_t len = 0;
    assert(tx2IsPending() && APRS_rf2TxBusy() && !txIdle());
    uint8_t *data = tx2Dequeue(&len, start);
    assert(data && len == line.size() && !memcmp(data, line.data(), len));
    free(data);
    assert(!tx2IsPending() && APRS_rf2TxBusy() == start);
}
#endif

static void testDestinations()
{
    rf.clear();
    aprsClient.up = false;
    assert(push(line, RF_CHANNEL | INET_CHANNEL | RF2_CHANNEL));
    pollAfter();
    assert(rf.size() == 1 && rf.front() == line && !txIdle());
    finish();
#ifdef RF2
    dequeueSecondRadio(true);
#else
    assert(!push(line, RF2_CHANNEL));
#endif
    // A short TCP payload write must retain only the Internet destination.
    aprsClient.up = true;
    aprsClient.remaining = 4;
    pollAfter();
    assert(!aprsClient.up && !txIdle() && aprsClient.output == line.substr(0, 4));
    pollAfter();
    assert(!txIdle() && rf.size() == 1);
    aprsClient = Socket{};
    pollAfter();
    assert(aprsClient.output == line + "\r\n" && rf.size() == 1);
#ifdef RF2
    assert(!txIdle() && !tx2IsPending());
    config.rf1.en = false;
    assert(txIdle());
    config.rf1.en = true;
    rf2TxActive = false;
    assert(push(line, RF2_CHANNEL));
    pollAfter();
    dequeueSecondRadio(false);
    assert(txIdle());
    // A contended RF2 mutex is busy, even if the pending slot looks empty.
    std::lock_guard<std::mutex> held(*tx2Mutex);
    std::thread observer([] { assert(!txIdle()); });
    observer.join();
#endif
}

static void testRetry()
{
    assert(txIdle());
    config.rf.en = false;
    ax25_stateTx = true;
    assert(txIdle());
    aprsClient = Socket{};
    aprsClient.remaining = line.size() + 1;
    assert(push(line, RF_CHANNEL | INET_CHANNEL));
    pollAfter();
    assert(!aprsClient.up && !txIdle() && aprsClient.output == line + "\r");
    aprsClient = Socket{};
    pollAfter();
    assert(txIdle() && aprsClient.output == line + "\r\n");
    config.rf.en = true;
    assert(!txIdle());
    ax25_stateTx = false;
    assert(txIdle());
}

// While the settings of a radio change, its packets wait and nothing is decided for them.
static void testSettingUp()
{
    rf.clear();
    aprsClient = Socket{};
    settingUp[0] = true;
    assert(push(line, RF_CHANNEL | INET_CHANNEL));
    pollAfter();
    config.rf.en = false; // half of the new settings
    pollAfter();
    assert(!settingsHeld && !txIdle() && rf.empty() && aprsClient.output.empty());
    config.rf.en = true;
    // Settings that do not fit can stay for good: the Internet and the sleep do not wait.
    misfit = true;
    pollAfter();
    assert(rf.empty() && aprsClient.output == line + "\r\n" && txIdle());
    misfit = settingUp[0] = false;
    pollAfter();
    assert(rf.size() == 1 && rf.front() == line);
    finish();
    pollAfter();
    assert(txIdle() && rf.size() == 1 && aprsClient.output == line + "\r\n");
#ifdef RF2
    settingUp[1] = true;
    assert(push(line, RF_CHANNEL | RF2_CHANNEL));
    pollAfter();
    assert(rf.size() == 2 && !tx2IsPending() && !txIdle()); // the other radio does not wait
    finish();
    settingUp[1] = false;
    pollAfter();
    assert(rf.size() == 2);
    dequeueSecondRadio(false);
    assert(txIdle());
#endif
}

// In a rest a packet for both ways goes to the Internet at once and keeps its place and
// its age for the radio. The device may sleep on when only a failed radio waits for it.
static void testRest()
{
    rf.clear();
    aprsClient = Socket{};
    resting = true;
    const uint32_t made = millis();
    assert(push(line, RF_CHANNEL | INET_CHANNEL));
#ifdef RF2
    assert(push(line, RF2_CHANNEL));
#endif
    pollAfter(4000); // The time slot is free.
    assert(aprsClient.output == line + "\r\n" && rf.empty() && !ax25_stateTx && !txIdle());
#ifdef RF2
    assert(!tx2IsPending());
#endif
    // A full queue gives nothing up for a rest, which may be short.
    while (push(line + "x", RF_CHANNEL))
        ;
    pollAfter(100);
    assert(!push(line, RF_CHANNEL));
    radioFailed[0] = true;
#ifdef RF2
    radioFailed[1] = true;
#endif
    assert(txIdle()); // The queue alone decides: no packet entered a radio meanwhile.
    radioFailed[0] = false;
#ifdef RF2
    radioFailed[1] = false;
#endif
    assert(!txIdle());
    resting = false;
#ifdef RF2
    pollAfter();
    dequeueSecondRadio(false);
    constexpr size_t others = 1;
#else
    constexpr size_t others = 0;
#endif
    while (!txIdle())
    {
        const size_t before = rf.size();
        pollAfter();
        assert(rf.size() == before || rf.back() != line || rfQueuedMs == made);
        if (ax25_stateTx)
            finish();
    }
    assert(rf.size() == PKGTXSIZE - others && std::count(rf.begin(), rf.end(), line) == 1);
}

// Before a restart no packet follows the frame on air. The same before a cut of the supply,
// after which they go out.
static void testRestart(bool cut)
{
    rf.clear();
    (cut ? radiosHeld = true : systemRebootPending = true);
    assert(push(line, RF_CHANNEL));
#ifdef RF2
    assert(push(line, RF2_CHANNEL));
#endif
    pollAfter();
    assert(rf.empty() && !ax25_stateTx && !txIdle());
#ifdef RF2
    assert(!tx2IsPending());
#endif
    systemRebootPending = radiosHeld = false;
    pollAfter();
    assert(rf.size() == 1);
    finish();
#ifdef RF2
    dequeueSecondRadio(false);
#endif
    assert(txIdle());
}

// A failed radio keeps one frame. That stops neither the Internet nor other packets,
// and nothing stays awake for it.
static void testFailedRadio()
{
    rf.clear();
    aprsClient = Socket{};
    for (const uint32_t start : {tick.load(), UINT32_MAX - 30000})
    {
        tick = start;
        rf.clear();
        radioFailed[0] = true;
        const uint32_t made = millis();
        assert(push(line + "0", RF_CHANNEL));
        pollAfter(100);
        assert(rf.size() == 1 && rfQueuedMs == made && ax25_stateTx && txIdle());
        aprsClient = Socket{};
        assert(push(line + "1", RF_CHANNEL | INET_CHANNEL));
        pollAfter(100);
        assert(aprsClient.output == line + "1\r\n");
        // The queue is full of packets for this radio: the oldest gives way.
        for (int i = 2; i <= PKGTXSIZE; ++i)
            assert(push(line + std::to_string(i), RF_CHANNEL));
        assert(!push(line, INET_CHANNEL));
        aprsClient = Socket{};
        for (int i = 0; i < 20; ++i)
        {
            pollAfter(10);
            assert(push(line, INET_CHANNEL));
            pollAfter(10);
            // This one has left, and no further packet had to go.
            assert(aprsClient.output == line + "\r\n" && rf.size() == 1);
            aprsClient = Socket{};
        }
        assert(txIdle());
        // The radio works again: the others follow, each once.
        radioFailed[0] = false;
        assert(!txIdle());
        for (int i = 0; i < PKGTXSIZE + 2; ++i)
        {
            if (ax25_stateTx)
                finish();
            pollAfter();
        }
        std::vector<std::string> expected{line + "0"};
        for (int i = 2; i <= PKGTXSIZE; ++i)
            expected.push_back(line + std::to_string(i));
        for (const auto &text : expected)
            assert(std::count(rf.begin(), rf.end(), text) == 1);
        assert(rf.size() == expected.size() && txIdle());
#ifdef RF2
        // The other radio goes on.
        radioFailed[1] = true;
        assert(push(line, RF2_CHANNEL) && push(line, RF2_CHANNEL | RF_CHANNEL));
        pollAfter();
        pollAfter();
        assert(rf.size() == expected.size() + 1 && tx2IsPending() && tx2Snapshot().queuedMs != 0);
        finish();
        assert(txIdle());
        radioFailed[1] = false;
        dequeueSecondRadio(false);
        pollAfter();
        dequeueSecondRadio(false);
        assert(txIdle());
#endif
    }
}

// Packets heard on RF wait for a login, never in the way of the radio or of a sleep.
static void testHeard()
{
    const auto heard = [](int n) {
        const std::string text = line + std::to_string(n);
        return pkgTxPushHeard(text.c_str(), text.size());
    };
    constexpr int half = PKGTXSIZE / 2;
    for (const uint32_t start : {tick.load(), UINT32_MAX - 30000})
    {
        tick = start;
        rf.clear();
        status.rf2inet = status.dropCount = 0;
        aprsClient = Socket{};
        // With a login each one leaves at the next pass, as many as come.
        for (int i = 0; i < PKGTXSIZE; ++i)
            assert(heard(i));
        assert(!heard(PKGTXSIZE) && !txIdle());
        pollAfter(100);
        assert(txIdle() && status.rf2inet == PKGTXSIZE && status.dropCount == 0);

        status.rf2inet = status.dropCount = 0;
        aprsClient = Socket{};
        aprsClient.up = false;
        for (int i = 0; i < half; ++i)
            assert(heard(i));
        assert(!heard(half) && txIdle());
        // The other half stays for everything else, which leaves as before.
        for (int i = half; i < PKGTXSIZE; ++i)
            assert(push(line, RF_CHANNEL));
        assert(!push(line, RF_CHANNEL));
        for (int i = half; i < PKGTXSIZE; ++i)
        {
            assert(!txIdle());
            pollAfter();
            finish();
        }
        assert(rf.size() == size_t(PKGTXSIZE - half) && txIdle() && status.rf2inet == 0);
        // The login comes in time: all of them, each once.
        aprsClient.up = true;
        assert(!txIdle());
        pollAfter(100);
        std::string got = aprsClient.output;
        for (int i = 0; i < half; ++i)
        {
            const std::string one = line + std::to_string(i) + "\r\n";
            const size_t at = got.find(one);
            assert(at != std::string::npos);
            got.erase(at, one.size());
        }
        assert(got.empty() && txIdle() && status.rf2inet == half && status.dropCount == 0);

        // It comes too late, or the write breaks off: counted once, as dropped.
        aprsClient = Socket{};
        aprsClient.remaining = 4;
        assert(heard(0));
        pollAfter(100);
        assert(!aprsClient.up && status.dropCount == 0);
        pollAfter(24900);
        assert(status.dropCount == 0);
        aprsClient = Socket{};
        pollAfter(1);
        assert(aprsClient.output.empty() && status.dropCount == 1 && status.rf2inet == half);
        // At the limit it still goes, and our own packets have more time.
        aprsClient.up = false;
        assert(heard(0) && push(line, INET_CHANNEL));
        pollAfter(24999);
        aprsClient.up = true;
        pollAfter(1);
        assert(aprsClient.output == line + "0\r\n" + line + "\r\n" || aprsClient.output == line + "\r\n" + line + "0\r\n");
        assert(status.dropCount == 1 && status.rf2inet == half + 1);
        aprsClient = Socket{};
        aprsClient.up = false;
        assert(heard(0) && push(line, INET_CHANNEL));
        pollAfter(25001);
        assert(status.dropCount == 2 && !txIdle());
        aprsClient.up = true;
        pollAfter(34999);
        assert(aprsClient.output == line + "\r\n" && txIdle());
        status.dropCount = 1;
        status.rf2inet = half;
        // The IGate is switched off meanwhile.
        aprsClient.up = false;
        assert(heard(0));
        config.igate_en = false;
        pollAfter(100);
        config.igate_en = true;
        assert(status.dropCount == 2);
        // Our own packets are none of these, also in a slot that held one.
        for (int i = 0; i < PKGTXSIZE; ++i)
            assert(push(line, INET_CHANNEL));
        assert(!txIdle());
        pollAfter(60001);
        assert(status.dropCount == 2 && status.rf2inet == half);
        aprsClient = Socket{};
        pollAfter(100);
        assert(txIdle());
    }
}

// What waits for a login or for a failed radio when Mode C sleeps is lost, and counted by the
// next start, once.
static void testLostInSleep()
{
    keepLostInSleep();
    assert(txLostInSleep == 0);
    aprsClient = Socket{};
    aprsClient.up = false;
    radioFailed[0] = true;
    assert(pkgTxPushHeard(line.c_str(), line.size()) && push(line, RF_CHANNEL));
    assert(txIdle());
    keepLostInSleep();
    assert(txLostInSleep == 2);
    for (auto &slot : slots) // The start.
        slot = {};
    status.rf2inet = status.dropCount = 0;
    countLostInSleep();
    assert(status.dropCount == 2 && txLostInSleep == 0);
    countLostInSleep();
    assert(status.dropCount == 2);
    status.rf2inet = status.dropCount = 0;
    radioFailed[0] = false;
    aprsClient = Socket{};
}

static void testCbDelivery()
{
    const std::string text = "1TEST>APRS:>hello";
    aprsClient = Socket{};
    status.rf2inet = status.dropCount = 0;
    const auto priorPort = config.aprs_port;
    config.aprs_port = 14580;
    for (int fault = 0; fault < 3; ++fault)
    {
        aprsUDP = Socket{};
        if (fault == 0) aprsUDP.up = false;
        if (fault == 1) aprsUDP.remaining = 5;
        if (fault == 2) aprsUDP.endOk = false;
        assert(pkgTxPushHeard(text.c_str(), text.size()));
        pollAfter(100);
        assert(txIdle() && !status.rf2inet && status.dropCount == unsigned(fault + 1));
        pollAfter(100);
        assert(aprsUDP.begins == 1 && aprsUDP.ends == unsigned(fault == 2));
        assert(aprsClient.output.empty());
    }
    aprsUDP = Socket{};
    assert(pkgTxPushHeard(text.c_str(), text.size()));
    pollAfter(100);
    assert(txIdle() && status.rf2inet == 1 && status.dropCount == 3);
    assert(aprsUDP.begins == 1 && aprsUDP.ends == 1);
    // Local CB traffic has no heard counter but still counts one failure.
    aprsUDP.up = false;
    assert(push(text, INET_CHANNEL));
    pollAfter(100);
    assert(txIdle() && status.rf2inet == 1 && status.dropCount == 4);
    config.aprs_port = priorPort;
    aprsUDP = Socket{};
}

static void testConcurrentProducers()
{
    config.tx_timeslot = 0;
    rf.clear();
    std::atomic<int> done{0};
    auto producer = [&](int id) {
        for (int i = 0; i < 1000; ++i)
        {
            const auto text = line + std::to_string(id * 1000 + i);
            while (!push(text))
                std::this_thread::yield();
        }
        ++done;
    };
    std::thread a(producer, 0), b(producer, 1);
    while (done < 2 || !txIdle())
    {
        pollAfter(2);
        if (ax25_stateTx)
            finish();
    }
    a.join();
    b.join();
    std::set<std::string> seen(rf.begin(), rf.end());
    assert(rf.size() == 2000 && seen.size() == 2000);
    for (int i = 0; i < 2000; ++i)
        assert(seen.count(line + std::to_string(i)));
}

int main()
{
    txQueue = slots;
    testQueue();
    testDigi();
    testDestinations();
    testRetry();
    testSettingUp();
    testFailedRadio();
    testRest();
    testRestart(false);
    testRestart(true);
    testHeard();
    testLostInSleep();
    testCbDelivery();
    testConcurrentProducers();
#ifdef RF2
    constexpr int radios = 2;
#else
    constexpr int radios = 1;
#endif
    printf("PASS slots=%d radios=%d queue/digi/expiry/retry/sleep/concurrent=2000\n",
           PKGTXSIZE, radios);
}
