#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#define IRAM_ATTR
#define ICACHE_RAM_ATTR
#define log_d(...) ((void)0)
#include "RadioRx.hpp"
#include "RadioPolicy.hpp"
#include "RadioSettings.hpp"
#include "types.h"
#include "radio/rx_info.h"

// Inject interrupts synchronously inside the HAL call to make edge timing repeatable.
static bool fifoMutex;
struct RadioLock
{
    explicit RadioLock(bool &held) { assert(&held == &fifoMutex && !held); held = true; }
    ~RadioLock() { fifoMutex = false; }
};

struct IRadioHal
{
    float level, snr, error;
    unsigned reads = 0, qualityReads = 0, errorReads = 0, starts = 0, chunks = 0;
    bool lora = true, complete = false;
    void (*duringRead)() = nullptr;
    void (*duringStart)() = nullptr;

    float getRSSI(bool packet, bool skipReceive)
    {
        assert(packet == lora && skipReceive != lora);
        ++reads;
        return level;
    }
    float getSNR() { assert(lora); ++qualityReads; return snr; }
    float getFrequencyError() { assert(lora); ++errorReads; return error; }
    void setSyncWord(uint8_t *word, size_t n) { assert(n == 1 && word[0] == 0xd9); }
    void startReceive()
    {
        ++starts;
        if (duringStart)
            duringStart();
    }
    bool fifoGet(uint8_t *data, int limit, int *length)
    {
        assert(fifoMutex && *length < limit);
        data[(*length)++] = ++chunks;
        if (duringRead)
            duringRead();
        return complete;
    }
};

static IRadioHal first{-89.5f, 4.5f, -810}, second{-67, -3.5f, 222};
static IRadioHal *radioHal = &first, *radioHal1 = &second;
static RadioRx rxState, rxState1;
static uint8_t rxBuff[MAX_RFBUFF], rx1Buff[MAX_RFBUFF];
static int rxBuffLen, rx1BuffLen;
static float fifoRssi, fifoRssi1;
static unsigned long rxTimeout, rxTimeout1;
static bool fifoTaskHandle = true, fifoTaskHandle1 = true;
static std::atomic<bool> rf2TxActive{false};
static std::atomic<uint32_t> rf2TxDone{0};
static unsigned long millis() { return 123; }

// Poll-side radio settings (RF1 and RF2) as LibAPRS keeps them.
static fw::radio::RadioSettings rf1Settings = [] {
    fw::radio::RadioSettings s;
    s.type = RF_SX1262; s.mode = RF_MODE_LoRa; s.lnaExtDb = 8; s.rxBoost = true; s.bandwidthKhz = 125;
    return s;
}();
static fw::radio::RadioSettings rf2Settings = [] {
    fw::radio::RadioSettings s;
    s.type = RF_SX1276; s.mode = RF_MODE_LoRa; s.lnaExtDb = 3; s.rxBoost = true; s.bandwidthKhz = 250;
    return s;
}();

#include "handlers.inc"

static void checkSignal(const rfRxInfoType &sample, uint8_t channel, float rssi,
                        float snr = 0, float error = 0)
{
    assert(sample.rfch == channel && std::fabs(sample.rssi - rssi) < 0.001f);
    assert(sample.snr == snr && sample.freqErr == error);
}

static void packetEvents()
{
    // Edges while disabled, repeated edges and the RF2 TX completion IRQ.
    setFlag();
    fifoGet1();
    assert(rxState.disabled() && rxState1.disabled());
    first.duringStart = setFlag;
    startRx();
    first.duringStart = nullptr;
    startRx1();
    rf2TxActive = true;
    setFlag1();
    assert(rf2TxDone.load() && !rxState1.takeReady());
    rf2TxActive = false;
    setFlag1();
    setFlag();
    fifoGet();
    assert(rxState1.takeReady() && !rxState1.takeReady());
    assert(!rxState.pending() && rxState.takeReady() && !rxState.takeReady());
    assert(rxState.disabled() && rxState1.disabled());
    checkSignal(radioRecvStatus(), 1, -99.5f, 4.5f, -810);
    checkSignal(radioRecvStatus1(), 2, -70, -3.5f, 222);

    // SX126x fallback: 125 kHz noise floor with 6 dB NF is -117.0309 dBm.
    first.level = second.level = -127;
    for (const auto type : {RF_SX1261, RF_SX1262, RF_SX1268, RF_SX126x})
    {
        rf1Settings.type = type;
        checkSignal(radioRecvStatus(), 1, -122.5309f, 4.5f, -810);
    }
    rf1Settings.rxBoost = false;
    checkSignal(radioRecvStatus(), 1, -120.5309f, 4.5f, -810);
    // SX1276 uses its actual RSSI even with the boost flag set.
    checkSignal(radioRecvStatus1(), 2, -130, -3.5f, 222);
    rf2Settings.type = RF_SX1262;
    checkSignal(radioRecvStatus1(), 2, -122.5206f, -3.5f, 222);
    assert(first.qualityReads == first.reads && first.errorReads == first.reads);
    assert(second.qualityReads == second.reads && second.errorReads == second.reads);
}

static void fifoEvents()
{
    rf1Settings.type = RF_SX1276;
    rf2Settings.type = RF_SX1278;
    rf1Settings.mode = RF_MODE_GFSK;
    rf2Settings.mode = RF_MODE_G3RUH;
    first.lora = second.lora = false;
    first.level = -97;
    second.level = -80;
    checkSignal(radioRecvStatus(), 1, -105);
    checkSignal(radioRecvStatus1(), 2, -83);
    const unsigned a = first.reads, b = second.reads;
    startRx();
    startRx1();
    fifoGet();
    fifoGet1();
    first.duringRead = fifoGet;
    serviceRxFifo();
    assert(rxState.pending() && rxState1.pending());
    assert(rxBuffLen == 1 && rx1BuffLen == 0 && !rxState.takeReady());
    second.complete = true;
    serviceRxFifo1();
    assert(rxState1.takeReady() && !rxState1.takeReady());
    assert(rx1BuffLen == 1 && fifoRssi1 == -83 && rxState.pending());
    // A later chunk in RF1 must keep the signal from the first transfer.
    first.level = -45;
    first.complete = true;
    serviceRxFifo();
    assert(!rxState.pending() && rxState.takeReady() && !rxState.takeReady());
    assert(rxBuffLen == 2 && rxBuff[0] == 1 && rxBuff[1] == 2 && fifoRssi == -105);
    assert(first.reads == a + 1 && second.reads == b + 1);

    // Rearm clears the old length. Disable cancels a queued edge before SPI.
    first.duringRead = nullptr;
    startRx();
    startRx1();
    assert(rxBuffLen == 0 && rx1BuffLen == 0 && !rxBuff[0] && !rx1Buff[0]);
    fifoGet();
    fifoGet1();
    disableInterrupt1();
    serviceRxFifo1();
    assert(second.chunks == 1 && rxState1.disabled());
    serviceRxFifo();
    assert(rxState.takeReady() && fifoRssi == -53 && rxBuffLen == 1);
    disableInterrupt();
    assert(!fifoMutex && rxState.disabled());
}

static void modeChanges()
{
    first.level = -127;
    first.lora = false;
    // No LoRa fallback, SNR or frequency error on non-LoRa frames.
    for (const auto mode : {RF_MODE_GFSK, RF_MODE_G3RUH, RF_MODE_AIS})
        checkSignal(readSignal(&first, 1, RF_SX1262, mode, 8, true, 125), 1, -137);
    rf1Settings.mode = RF_MODE_LoRa;
    first.lora = true;
    first.level = -76;
    first.snr = 7.25f;
    first.error = 174;
    startRx();
    setFlag();
    assert(rxState.takeReady());
    checkSignal(radioRecvStatus(), 1, -84, 7.25f, 174);
    assert(first.starts == 4 && second.starts == 3);
}

int main()
{
    packetEvents();
    fifoEvents();
    modeChanges();
    puts("Radio RX passed: dual IRQ, FIFO overlap, rearm, RF metadata, gain and mode changes");
}
