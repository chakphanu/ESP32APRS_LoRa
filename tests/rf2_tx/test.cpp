#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <cstdlib>
#include "RadioRx.hpp"
#include "RadioPolicy.hpp"
#include "RadioSettings.hpp"
#include "modes.inc"

#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
#define log_d(...) ((void)0)
constexpr int RADIOLIB_ERR_NONE = 0, RADIOLIB_ERR_PACKET_TOO_LONG = -4;
struct Config {
    uint8_t rf1_type = RF_SX1278, rf1_mode = RF_MODE_GFSK;
    int8_t rf1_dio0_gpio = 6, rf1_dio1_gpio = 5;
    bool rf1_en = true, rf1_cad = false;
};
static Config config;
// APRS_poll copies the live settings at the start of each pass.
static fw::radio::RadioSettings rf2Settings;
static void syncSettings() {
    rf2Settings.enabled = config.rf1_en;
    rf2Settings.type = config.rf1_type;
    rf2Settings.mode = config.rf1_mode;
    rf2Settings.cad = config.rf1_cad;
    rf2Settings.dio1 = config.rf1_dio1_gpio;
}
static RadioRx rxState1;
static std::atomic<bool> rf2TxActive{false};
static std::atomic<uint32_t> rf2TxDone{0};
static unsigned long nowMs, rf2TxStart;
static fw::radio::CadGate cadGate1;
constexpr unsigned long rf2TxTimeoutMs = 30000;
static unsigned long millis() { return nowMs; }
static bool fifoMutex, fifoTaskHandle1 = true;
struct RadioLock {
    bool owns;
    explicit RadioLock(bool &held, int wait = -1) : owns(!held) {
        assert(owns || wait == 0);
        if (owns) held = true;
    }
    explicit operator bool() const { return owns; }
    ~RadioLock() { if (owns) fifoMutex = false; }
};

constexpr int RADIOLIB_CHANNEL_FREE = 0, RADIOLIB_PREAMBLE_DETECTED = 1, RADIOLIB_LORA_DETECTED = 2;
static bool cadFree = true;
static int scans = 0;
static unsigned long random(unsigned long lo, unsigned long hi) {
    assert(lo <= 300 && hi > 300);
    return 300;
}

struct IRadioHal {
    int scanChannel() { ++scans; return cadFree ? RADIOLIB_CHANNEL_FREE : RADIOLIB_LORA_DETECTED; }
    void (*dio0)() = nullptr;
    void (*dio1)() = nullptr;
    int length = -1, sentLength = -1, starts = 0, finishes = 0, rearms = 0;
    int fail = 0;
    bool failLength = false;
    void setDio0Action(void (*f)()) { dio0 = f; }
    void setFifoFullAction(void (*f)()) { dio1 = f; }
    int fixedPacketLengthMode(uint8_t n) {
        if (failLength) {
            failLength = false;
            return -1;
        }
        length = n;
        return 0;
    }
    int startTransmit(uint8_t *buf, size_t n) {
        assert(buf && n && !fifoMutex);
        ++starts;
        sentLength = length;
        return fail;
    }
    void finishTransmit() { ++finishes; }
};
struct RadioSlot {
    int8_t interruptPin = 5, txDonePin = -1;
#include "slot.inc"
};
static IRadioHal radio;
static auto *radioHal1 = &radio;
[[maybe_unused]] static RadioSlot radioSlot1;
static void startRx1() {
    ++radio.rearms;
    rxState1.arm();
}
static void APRS_init2(Config *) { rxState1.disable(); }
static size_t queued;
static bool hidePending, missDequeue, readyAtPending;
static bool tx2IsPending() {
    if (readyAtPending) rxState1.onDone();
    return !hidePending && queued != 0;
}
static uint8_t *tx2Dequeue(size_t *n, bool start) {
    if (!queued || missDequeue) return nullptr;
    *n = queued;
    queued = 0;
    rf2TxActive = start;
    auto *p = static_cast<uint8_t *>(malloc(*n));
    assert(p);
    return p;
}
#include "handlers.inc"

static void initFifo() {
    struct {
        void (*onFifo)();
        void (*onFifoTxDone)();
        RadioSlot &slot;
        int8_t dio0;
    } s{fifoGet1, setFifoTxDone1, radioSlot1, config.rf1_dio0_gpio};
    IRadioHal *hal = radioHal1;
#include "register.inc"
    syncSettings();
    startRx1();
}
#include "tx.inc"
static bool pollTx() { syncSettings(); return pollRf2Tx(); }
static void runTests() {
    initFifo();
    assert(radio.dio1 && radio.length == 0);
    assert(radio.dio0 && radio.dio0 != radio.dio1);
    radio.dio0();
    assert(!rxState1.takeReady());
    radio.dio1();
    assert(rxState1.takeFifo());
    queued = 21;
    radio.dio1();
    assert(!pollTx() && queued == 21 && rxState1.takeFifo());
    rxState1.finishFifo();
    assert(!pollTx() && queued == 21 && rxState1.takeReady());
    startRx1();
    fifoMutex = true;
    assert(!pollTx() && queued == 21);
    fifoMutex = false;
    assert(pollTx() && rf2TxActive && !queued);
    radio.dio0();
    assert(pollTx() && !rf2TxActive);
    const int completed = radio.finishes;
    for (uint8_t mode : {RF_MODE_GFSK, RF_MODE_G3RUH}) {
        config.rf1_mode = mode;
        for (size_t n : {17, 64}) {
            queued = n;
            assert(pollTx() && rf2TxActive && radio.sentLength == (int)n);
            assert(!pollTx() && rf2TxActive);
            radio.dio0();
            assert(pollTx() && !rf2TxActive && radio.length == 0);
        }
    }
    assert(radio.finishes == completed + 4);
    queued = 33;
    assert(pollTx());
    nowMs += rf2TxTimeoutMs + 1;
    assert(!pollTx() && !rf2TxActive && radio.finishes == completed + 5 && radio.length == 0);
    radio.fail = -1;
    queued = 32;
    assert(!pollTx() && !rf2TxActive && radio.length == 0);
    radio.fail = 0;
    const int starts = radio.starts;
    queued = 31;
    radio.failLength = true;
    assert(!pollTx() && !rf2TxActive && radio.length == 0);
    queued = 65;
    assert(!pollTx() && !rf2TxActive && radio.starts == starts);
    config.rf1_dio1_gpio = -1;
    radio.dio0 = setFlag1;
    radio.length = 64;
    queued = 25;
    assert(pollTx() && radio.sentLength == 25);
    radio.dio0();
    assert(pollTx() && radio.length == 64);
    config.rf1_mode = RF_MODE_LoRa;
    radio.length = -1;
    fifoTaskHandle1 = false;
    queued = 90;
    config.rf1_cad = true;
    readyAtPending = true;
    assert(!pollTx() && rxState1.takeReady() && queued == 90 && scans == 0);
    readyAtPending = false;
    startRx1();
    hidePending = true;
    assert(!pollTx() && queued == 90 && scans == 0);
    hidePending = false;
    nowMs = UINT32_MAX - 100;
    cadFree = false;
    assert(!pollTx() && queued == 90 && scans == 1 && !rxState1.disabled());
    nowMs = static_cast<uint32_t>(nowMs + 299);
    const int rearms = radio.rearms;
    assert(!pollTx() && queued == 90 && scans == 1 && radio.rearms == rearms);
    ++nowMs;
    cadFree = true;
    missDequeue = true;
    assert(!pollTx() && queued == 90 && scans == 2 && !rxState1.disabled());
    missDequeue = false;
    radio.dio0();
    assert(!pollTx() && queued == 90 && rxState1.takeReady() && scans == 2);
    startRx1();
    assert(pollTx() && radio.sentLength == -1 && scans == 3);
    config.rf1_en = false;
    radio.dio0();
    assert(pollTx() && !rf2TxActive && rxState1.disabled());
    puts("RF2 FIFO, packet sent, length restore, timeout, RX priority and CAD passed");
}
#ifdef ESP_PLATFORM
extern "C" void app_main() { runTests(); puts("TEST_END"); }
#else
int main() { runTests(); }
#endif
