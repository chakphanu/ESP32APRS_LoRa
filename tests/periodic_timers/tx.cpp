// src/aprs/tx.cpp with a simulated clock across the wrap of millis(). Host only.
#include <assert.h>
#include <atomic>
#include <mutex>
#include <stdio.h>
#include <string>
#include <vector>
#include "aprs/tx_internal.h"
#include "app/statistics.h"
#include "config.h"
#include "network/aprs_is.h"
#include "radio/setup.h"
#include "NetworkUdp.h"
#include "LibAPRSesp.h"

uint16_t txLostInSleep;
static bool settingsHeld;
bool fw::radio::setupHeld(uint8_t) { return false; }
fw::settings::Edit::Edit(bool) : locked_(!settingsHeld) { settingsHeld = true; }
fw::settings::Edit::~Edit() { settingsHeld = false; }
fw::radio::SameSettings::SameSettings(uint8_t) : same_(true) {}

static uint32_t tick;
uint32_t millis() { return tick; }
std::atomic<uint32_t> timeSleep{0};
std::atomic<bool> radioPollStarted{true};
std::atomic<bool> ax25_stateTx{false};
volatile bool systemRebootPending = false;
std::atomic<bool> radiosHeld{false};
bool APRS_radioResting() { return false; }
fw::radio::RadioStatus APRS_radioStatus(uint8_t) { return {fw::radio::LinkState::Listening, false, 0, false}; }
bool APRS_txUnderWay(uint8_t) { return ax25_stateTx; }

struct Frame
{
    uint32_t at;
    std::string text;
};
static std::vector<Frame> sent;
void APRS_sendTNC2Pkt(uint8_t *data, size_t len, uint32_t)
{
    sent.push_back({tick, std::string(reinterpret_cast<char *>(data), len)});
    ax25_stateTx = true;
}
bool aprsUplinkActive() { return false; }
bool aprsWriteLine(const char *, size_t) { return false; }
statusType status;
Configuration config;
static txQueueType slots[PKGTXSIZE]{};

static const std::string line = "HS5TQA-1>APRS-2,WIDE1-1:>On air";

static bool push(const std::string &text, int delay = 0)
{
    return pkgTxPush(text.c_str(), text.size(), delay, RF_CHANNEL, nullptr);
}

// One pass of taskAPRS at the given time. The radio is free again at once.
static void passAt(uint32_t at)
{
    tick = at;
    pkgTxSend();
    if (ax25_stateTx)
    {
        aprs_tx_callback(true);
        ax25_stateTx = false;
    }
}

int main()
{
    txQueue = slots;
    config.trk_en = true;
    uint32_t base = UINT32_MAX - 200000000u;
    for (uint32_t before = 0; before <= 9000; before += 100)
    {
        const uint32_t start = 0u - before;
        // One frame far back, so that the time slot is free at the start.
        tick = base;
        assert(push(line));
        passAt(base + 2000);
        sent.clear();

        // Three frames: one per time slot, none twice, across the wrap.
        tick = start;
        for (int i = 0; i < 3; ++i)
            assert(push(line + std::to_string(i)));
        for (uint32_t elapsed = 100; elapsed <= 10000; elapsed += 100)
            passAt(start + elapsed);
        assert(sent.size() == 3);
        for (size_t i = 0; i < sent.size(); ++i)
        {
            assert(sent[i].at == start + 100 + 2000 * uint32_t(i));
            assert(sent[i].text == line + std::to_string(i));
        }
        assert(timeSleep.load() == sent.back().at + 5000);

        // A delayed frame goes on the first pass after its delay.
        uint32_t queued = start + 20000;
        tick = queued;
        assert(push(line, 5000));
        sent.clear();
        passAt(queued + 5000);
        assert(sent.empty());
        passAt(queued + 5001);
        assert(sent.size() == 1);
        passAt(queued + 8000);
        assert(sent.size() == 1 && txIdle());

        // The age limit: sent at exactly 60 s, dropped 1 ms later.
        queued = start + 40000;
        tick = queued;
        assert(push(line));
        sent.clear();
        passAt(queued + 60000);
        assert(sent.size() == 1);
        queued += 100000;
        tick = queued;
        assert(push(line));
        passAt(queued + 60001);
        assert(sent.size() == 1 && txIdle());
        base += 100000;
    }
    // Delay, age limit and time slot with the frame queued before the wrap and
    // judged after it.
    for (uint32_t before = 1; before <= 60000; before += 499)
    {
        const uint32_t queued = 0u - before;
        tick = base;
        assert(push(line));
        passAt(base + 2000);
        sent.clear();
        tick = queued;
        assert(push(line));
        passAt(queued + 60000);
        assert(sent.size() == 1);
        tick = base += 100000;
        assert(push(line));
        passAt(base + 2000);
        sent.clear();
        tick = queued;
        assert(push(line));
        passAt(queued + 60001);
        assert(sent.empty() && txIdle());
        base += 100000;
    }
    // A repeated packet is held back for 30 s after it went on air, also across the wrap.
    for (uint32_t before = 0; before <= 31000; before += 1000)
    {
        AX25Msg packet{};
        strcpy(packet.src.call, "HS5TQA");
        packet.len = 8;
        packet.info[0] = uint8_t(before / 1000);
        const DigiKey key = DigiKey::from(packet);
        const uint32_t start = 0u - before;
        tick = base;
        assert(push(line));
        passAt(base + 2000);
        sent.clear();
        tick = start;
        assert(!suppressDigi(packet, key));
        assert(pkgTxPush(line.c_str(), line.size(), 0, RF_CHANNEL, &key));
        passAt(start + 100);
        assert(sent.size() == 1);
        tick = start + 100 + 29999;
        assert(suppressDigi(packet, key));
        tick = start + 100 + 30000;
        assert(!suppressDigi(packet, key));
        base += 100000;
    }
    puts("TX queue rollover tests passed");
}
