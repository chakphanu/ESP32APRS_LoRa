// Runs single poll cases against the fake HAL of tests/radio_oracle and
// asserts on the result, where the oracle only compares whole traces.
#define main oracle_main
#include "oracle.cpp"
#undef main
#include <map>
#include "radio_internal.h"
#include "radio_policy.h"
#include "rx_load.h"
#include "radio/rest_claim.h"
#if CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND
#include <driver/gpio.h>
#endif

void fifoAdd(); // ISR of the RF1 transmit FIFO
extern const SemaphoreHandle_t radioMutex, fifoMutex;

// Completes `first`, then replaces it by the shorter `next` after the poll
// has read the length of `first`.
static void receiveReplaced(int channel, const Bytes &first, const Bytes &next)
{
    radios[channel - 1].rxNext = next;
    inject(channel, first, false);
    poll("shorter packet lands between the two reads");
}

// A LoRa text line has no FCS, so a stale tail would reach the application.
static void loraStaleTail()
{
    configure(RF_MODE_LoRa, RF_SX1262, false, false);
    init();
    for (int channel = 1; channel <= radioCount; channel++)
    {
        inject(channel, prefixPacket(secondPacket), false);
        poll("reference");
        const Bytes expected = lastBody;
        receiveReplaced(channel, prefixPacket(longPacket), prefixPacket(secondPacket));
        assert(lastBody == expected);
        // The longer packet itself must not be what the test compares.
        inject(channel, prefixPacket(longPacket), false);
        poll("long packet");
        assert(lastBody != expected);
        receiveReplaced(channel, prefixPacket(longPacket), prefixPacket(secondPacket));
        assert(lastBody == expected);
    }
}

// The AIS decoder walks through every message in the buffer. The first packet
// here, once decoded in place, leaves a complete message where the shorter
// one ends.
static void aisStaleTail()
{
    configure(RF_MODE_AIS, RF_SX1262, false, false);
    init();
    Bytes message = fixtureAis();
    message.pop_back(); // Padding: the next message follows the closing flag.
    Bytes left(message.size());
    // NRZI carries no polarity: continue from the level the message ends on.
    const uint8_t level = message.back() & 1 ? 0xff : 0;
    for (const uint8_t b : message)
        left.push_back(b ^ level);
    const Bytes first = transform(left, true, false);
    for (int channel = 1; channel <= radioCount; channel++)
    {
        inject(channel, first, false);
        poll("leaves a message behind");
        const int before = rxCallbacks;
        receiveReplaced(channel, first, message);
        assert(rxCallbacks == before + 1);
    }
}

static Bytes gfskText(const std::string &text)
{
    return transform(bytes(text), false, false);
}

// The same exchange of packets in the FSK buffer, which each rearm clears.
static void fskStaleTail()
{
    configure(RF_MODE_GFSK, RF_SX1278, false, false);
    init();
    for (int channel = 1; channel <= radioCount; channel++)
    {
        inject(channel, gfskText(secondPacket), false);
        poll("reference");
        const Bytes expected = lastBody;
        inject(channel, gfskText(shortPacket), false);
        poll("longer packet");
        receiveReplaced(channel, gfskText(shortPacket), gfskText(secondPacket));
        assert(lastBody == expected);
    }
}

// A long SX127x frame may still need a refill after transmit() returned.
static void refillDuringHold()
{
    configure(RF_MODE_GFSK, RF_SX1278, true, true);
    init();
    onDelay = [](unsigned long ms) {
        if (ms != 100)
            return;
        assert(radios[0].fifoAdds == 0);
        fire(1, true);
        runWorker(1);
        assert(radios[0].fifoAdds == 1);
    };
    send(1, longPacket);
    poll("refill in the hold");
    assert(radios[0].fifoAdds == 1 && txCallbacks == 1);
}

// The worker must not read the workspace once the poll reuses it.
static void refillAfterTransmit()
{
    static Action refill;
    configure(RF_MODE_GFSK, RF_SX1278, true, true);
    init();
    onDelay = [](unsigned long ms) {
        if (ms == 100)
            refill = radios[0].fifo;
    };
    send(1, longPacket);
    poll("transmit without a refill");
    assert(refill && txCallbacks == 1);
    refill();
    runWorker(1);
    assert(radios[0].fifoAdds == 0);
}

// The FIFO worker reads the settings under fifoMutex, so the poll may only
// replace them while it owns that mutex.
static void settingsWhileFifoBusy()
{
    configure(RF_MODE_GFSK, RF_SX1278, true, true);
    init();
    for (int channel = 1; channel <= radioCount; channel++)
    {
        radios[channel - 1].rx = transform(ax25Packet(secondPacket), false, false);
        radios[channel - 1].onFifoRead = [] {
            const int owner = taskId;
            taskId = 0;
            const unsigned before = settingsReads;
            poll("while the worker holds the FIFO lock");
            assert(settingsReads == before);
            taskId = owner;
        };
        fire(channel, true);
        runWorker(channel);
        assert(!radios[channel - 1].onFifoRead);
        const unsigned before = settingsReads;
        poll("after the worker");
        assert(settingsReads == before + 1);
    }
}

static void unknownModeRearms()
{
    configure(99, RF_SX1262, false, true);
    init();
    for (int channel = 1; channel <= radioCount; channel++)
        for (int packet = 0; packet < 2; packet++)
        {
            const unsigned before = radios[channel - 1].receives;
            inject(channel, prefixPacket(secondPacket), false);
            poll("unknown mode");
            assert(radios[channel - 1].receives == before + 1 && rxCallbacks == 0);
        }
}

static void aisReadError()
{
    configure(RF_MODE_AIS, RF_SX1262, false, false);
    init();
    for (int channel = 1; channel <= radioCount; channel++)
    {
        const int before = rxCallbacks;
        inject(channel, fixtureAis(), false, RADIOLIB_ERR_CRC_MISMATCH);
        poll("failed read");
        assert(rxCallbacks == before);
        inject(channel, fixtureAis(), false);
        poll("good read");
        assert(rxCallbacks == before + 1);
    }
}

static void currentLimits()
{
    for (const int type : {RF_SX1231, RF_SX1233, RF_SX1261, RF_SX1262, RF_SX1268, RF_SX1272, RF_SX1273, RF_SX1276,
                           RF_SX1278, RF_SX1279, RF_SX1280, RF_SX1281, RF_SX1282, RF_SX126x})
    {
        const bool sx127x = type == RF_SX1272 || type == RF_SX1273 || type == RF_SX1276 || type == RF_SX1278 || type == RF_SX1279;
        configure(RF_MODE_LoRa, type, false, true);
        init();
#ifdef T_BEAM_S3_1W
        assert(radios[0].currentLimit == 140);
#else
        for (int channel = 1; channel <= radioCount; channel++)
            assert(radios[channel - 1].currentLimit == (sx127x ? 140 : 120));
#endif
    }
}

// Every SX126x type listens for packets of any length up to 255 bytes, after
// the setup and again after a transmit of a fixed length.
static void sx126xFskLength()
{
    for (const int type : {RF_SX1261, RF_SX1262, RF_SX1268, RF_SX126x})
        for (const int mode : {RF_MODE_G3RUH, RF_MODE_GFSK})
        {
            configure(mode, type, true, true);
            for (auto &radio : radios)
                radio.fixedLength = -1;
            init();
            for (int channel = 1; channel <= radioCount; channel++)
                assert(radios[channel - 1].fixedLength == 255 && radios[channel - 1].dio);
            rxBoth(mode == RF_MODE_G3RUH ? fixtureG3ruh(shortPacket) : transform(ax25Packet(shortPacket), false, false), false, true);
            txBoth(secondPacket, true, false);
            assert(radios[0].fixedLength == 255);
            rxBoth(mode == RF_MODE_G3RUH ? fixtureG3ruh(secondPacket) : transform(ax25Packet(secondPacket), false, false), false, true);
        }
}

// Setting RF1 up again drops a refill request of the previous setup. The
// worker would find nothing to send, but it would take the FIFO lock.
static void initDropsRefillRequest()
{
    configure(RF_MODE_GFSK, RF_SX1278, true, true);
    init();
    fifoAdd();
    init();
    const unsigned before = lockTakes;
    runWorker(1);
    assert(lockTakes == before && radios[0].fifoAdds == 0);
}

// The channel load and the CRC errors of each radio, as the web reads them.
static void rxLoadCounted()
{
    configure(RF_MODE_LoRa, RF_SX1262, false, false);
    init();
    const Bytes frame = prefixPacket("N0CALL>APRS:>" + std::string(44, 'x'));
    for (int channel = 1; channel <= radioCount; channel++)
    {
        const auto deliver = [&](int result) {
            radios[channel - 1].codingRate = 8;
            inject(channel, frame, false, result);
            poll("load");
        };
        // 60 bytes at 4/8: SF12 and 125 kHz on RF1, SF10 and 62.5 kHz with a
        // preamble of 12 on RF2.
        const uint32_t onAir = channel == 1 ? 3809 : 2494;
        auto seen = APRS_rxLoad(channel);
        assert(!seen.airtimeMs && seen.airtimeKnown && !seen.crcErrors);
        deliver(RADIOLIB_ERR_NONE);
        deliver(RADIOLIB_ERR_CRC_MISMATCH);
        // Another failure of the read tells nothing about the channel.
        deliver(RADIOLIB_ERR_SPI_CMD_FAILED);
        seen = APRS_rxLoad(channel);
        assert(seen.airtimeMs == 2 * onAir && seen.airtimeKnown && seen.crcErrors == 1);
    }
    assert(!APRS_rxLoad(0).crcErrors && !APRS_rxLoad(3).crcErrors);
    tick(60 * 60 * 1000);
    for (int channel = 1; channel <= radioCount; channel++)
    {
        const auto seen = APRS_rxLoad(channel);
        assert(!seen.airtimeMs && seen.airtimeKnown && seen.crcErrors == 1);
    }
}

// Without LoRa the airtime of a frame is not known.
static void rxLoadUnknown()
{
    configure(RF_MODE_GFSK, RF_SX1278, false, false);
    init();
    for (int channel = 1; channel <= radioCount; channel++)
    {
        inject(channel, gfskText(secondPacket), false);
        poll("load without LoRa");
        const auto seen = APRS_rxLoad(channel);
        assert(!seen.airtimeMs && !seen.airtimeKnown && !seen.crcErrors);
    }
}

// A frame sent with CAD off ends the wait of a busy channel. The next frame
// with CAD on gets the full wait, not an immediate transmit.
static void cadOffEndsWait()
{
    configure(RF_MODE_LoRa, RF_SX1262, false, true);
    for (int channel = 1; channel <= radioCount; channel++)
    {
        auto &radio = radios[channel - 1];
        auto setCad = [&](bool on) {
            if (channel == 1)
                config.rf.cad = on;
#ifdef RF2
            else
                config.rf1.cad = on;
#endif
        };
        radio.cadResult = RADIOLIB_LORA_DETECTED;
        setCad(true);
        init();
        radio.tx.clear();
        send(channel, secondPacket);
        poll("channel busy");
        assert(radio.tx.empty());
        setCad(false);
        poll("sent without CAD");
        assert(!radio.tx.empty());
        if (channel == 2)
        {
            fire(2, false);
            poll("RF2 done");
        }
        tick(5000);
        setCad(true);
        radio.tx.clear();
        send(channel, secondPacket);
        poll("channel busy for the next frame");
        assert(radio.tx.empty());
        tick(3001);
        poll("wait over");
        assert(!radio.tx.empty());
        if (channel == 2)
        {
            fire(2, false);
            poll("RF2 done");
        }
        setCad(false);
    }
}

static void configureLora(bool cad);

// During a backoff the receiver stays on: the passes neither scan nor rearm,
// and a frame is received without ending the wait.
static void listensDuringCadWait()
{
    configureLora(true);
    for (auto &radio : radios)
        radio.cadResult = RADIOLIB_LORA_DETECTED;
    init();
    for (int channel = 1; channel <= radioCount; channel++)
    {
        auto &radio = radios[channel - 1];
        radio.tx.clear();
        send(channel, shortPacket);
        poll("channel busy");
        const unsigned scans = radio.scans, receives = radio.receives;
        for (int pass = 0; pass < 19; pass++)
        {
            tick(10);
            poll("backoff");
        }
        assert(radio.scans == scans && radio.receives == receives && radio.tx.empty());
        const int before = rxCallbacks;
        inject(channel, prefixPacket(secondPacket), false);
        poll("receives in the backoff");
        assert(rxCallbacks == before + 1 && radio.scans == scans);
        tick(10);
        radio.cadResult = RADIOLIB_CHANNEL_FREE;
        poll("backoff over");
        assert(radio.scans == scans + 1 && !radio.tx.empty());
    }
}

static void configureLora(bool cad)
{
    configure(RF_MODE_LoRa, RF_SX1262, false, true);
    config.rf.cad = cad;
#ifdef RF2
    config.rf1.cad = cad;
#endif
}

static void enable(bool on)
{
    config.rf.en = on;
#ifdef RF2
    config.rf1.en = on;
#endif
}

// Sends `text` on one radio with an empty channel buffer beforehand.
static void sendFresh(int channel, const std::string &text)
{
    radios[channel - 1].tx.clear();
    send(channel, text);
}

static bool sentOn(int channel)
{
    return !radios[channel - 1].tx.empty();
}

#ifdef RF2
static void finishRf2()
{
    fire(2, false);
    poll("RF2 done");
    assert(!APRS_rf2TxBusy());
}
#endif

// While a frame is being received there is no scan, no transmit and no new
// receiver start, also with CAD off. A reception that never ends holds a frame only
// for a limited time.
static void holdsForReception()
{
    constexpr int preamble = static_cast<int>(fw::radio::Reception::Preamble);
    constexpr int header = static_cast<int>(fw::radio::Reception::Header);
    for (const bool cad : {false, true})
        for (int channel = 1; channel <= radioCount; channel++)
        {
            configureLora(cad);
            init();
            auto &radio = radios[channel - 1];
            radio.receptionClears = 0;
#ifdef RF2
            const auto &rf = channel == 2 ? config.rf1 : config.rf;
#else
            const auto &rf = config.rf;
#endif
            const uint32_t headerMs = fw::radio::rxHeaderLimitMs(rf.sf, rf.bw, rf.preamble);
            const uint32_t frameMs = fw::radio::rxFrameLimitMs(rf.sf, rf.bw, rf.preamble);
            const auto waits = [&](uint32_t ms) {
                const unsigned scans = radio.scans, receives = radio.receives;
                poll("reception seen");
                tick(ms - 1);
                poll("still receiving");
                assert(radio.scans == scans && radio.receives == receives && !sentOn(channel));
            };
            const auto goes = [&](const char *label) {
                const unsigned scans = radio.scans;
                poll(label);
                assert(sentOn(channel) && radio.scans == scans + (cad ? 1 : 0));
#ifdef RF2
                if (channel == 2)
                    finishRf2();
#endif
            };

            // A frame arrives, is delivered, and only then the queued one goes out.
            radio.reception = header;
            sendFresh(channel, shortPacket);
            waits(500);
            const int before = rxCallbacks;
            radio.reception = 0;
            inject(channel, prefixPacket(secondPacket), false);
            poll("frame received");
            assert(rxCallbacks == before + 1 && !sentOn(channel));
            tick(10);
            goes("reply after the frame");

            // A preamble that no header follows: cleared, and the frame goes out.
            radio.reception = preamble;
            sendFresh(channel, shortPacket);
            waits(headerMs);
            assert(radio.receptionClears == 0);
            tick(1);
            goes("preamble given up");
            assert(radio.receptionClears == 1);

            // A header whose frame never ends.
            radio.reception = header;
            sendFresh(channel, shortPacket);
            waits(frameMs);
            tick(1);
            goes("frame given up");
            assert(radio.receptionClears == 2);
        }
    // FSK has no such wait.
    configure(RF_MODE_G3RUH, RF_SX1262, false, true);
    init();
    radios[0].reception = header;
    sendFresh(1, shortPacket);
    poll("FSK sends");
    assert(sentOn(1));
}

// At SF12 and a narrow bandwidth the longest frame takes about as long as a frame to
// send may wait at all. The wait for a reception ends early enough that it still goes.
static void holdEndsBeforeAgeLimit()
{
    for (const bool cad : {false, true})
        for (int channel = 1; channel <= radioCount; channel++)
        {
            configureLora(cad);
            config.rf.sf = 12;
            config.rf.bw = 31.25;
#ifdef RF2
            config.rf1.sf = 12;
            config.rf1.bw = 31.25;
#endif
            init();
            auto &radio = radios[channel - 1];
            // A stale header flag, seen first as a preamble.
            radio.reception = static_cast<int>(fw::radio::Reception::Preamble);
            sendFresh(channel, shortPacket);
            poll("preamble");
            tick(4000);
            radio.reception = static_cast<int>(fw::radio::Reception::Header);
            poll("header");
            tick(45999);
            poll("still waiting");
            assert(!sentOn(channel));
            tick(1);
            poll("the frame must go now");
            assert(sentOn(channel));
            radio.reception = 0;
#ifdef RF2
            if (channel == 2)
                finishRf2();
#endif
        }
}

// A frame completes after the poll saw an idle receiver with a frame to send.
// It is delivered first; the queued frame goes out in the pass after that.
static void frameBeforeClaim()
{
    for (const bool cad : {false, true})
        for (int channel = 1; channel <= radioCount; channel++)
        {
            configureLora(cad);
            init();
            radios[channel - 1].rx = prefixPacket(secondPacket);
            sendFresh(channel, shortPacket);
            const int before = rxCallbacks;
            // Each poll step reads the clock once between its check and the claim.
            static int reads, landing;
            reads = 0;
            landing = channel;
            onMillis = [] {
                if (++reads == landing)
                    fire(landing, false);
            };
            poll("frame lands before the claim");
            onMillis = nullptr;
            assert(!sentOn(channel) && rxCallbacks == before);
            poll("frame delivered");
            assert(!sentOn(channel) && rxCallbacks == before + 1);
            poll("queued frame sent");
            assert(sentOn(channel));
#ifdef RF2
            if (channel == 2)
                finishRf2();
#endif
        }
}

// The poll does not wait for a FIFO worker that is reading a frame.
static void claimWhileFifoBusy()
{
    configure(RF_MODE_GFSK, RF_SX1278, true, true);
    init();
    for (int channel = 1; channel <= radioCount; channel++)
    {
        radios[channel - 1].rx = transform(ax25Packet(secondPacket), false, false);
        sendFresh(channel, shortPacket);
        static int busy;
        busy = channel;
        radios[channel - 1].onFifoRead = [] {
            const int owner = taskId;
            taskId = 0;
            poll("while the worker reads");
            assert(!sentOn(busy));
            taskId = owner;
        };
        const int before = rxCallbacks;
        while (radios[channel - 1].fifoOffset < radios[channel - 1].rx.size())
        {
            fire(channel, true);
            runWorker(channel);
        }
        poll("frame delivered");
        assert(rxCallbacks == before + 1 && !sentOn(channel));
        poll("queued frame sent");
        assert(sentOn(channel));
#ifdef RF2
        if (channel == 2)
            finishRf2();
#endif
    }
}

static bool initChannel(int channel) { return setUpRadio(channel); }

static bool txBusy(int channel)
{
#ifdef RF2
    if (channel == 2)
        return APRS_rf2TxBusy();
#endif
    return ax25_stateTx;
}

// The library repeats a call once for the codes that a working chip can give.
static bool triedTwice(int code)
{
    return code == RADIOLIB_ERR_SPI_WRITE_FAILED || code == RADIOLIB_ERR_CHIP_NOT_FOUND || (code <= -705 && code >= -707);
}

static bool shows(int channel, fw::radio::LinkState state, bool receiveOnly, int code)
{
    const fw::radio::RadioStatus shown = APRS_radioStatus(channel);
    return shown.state == state && shown.receiveOnly == receiveOnly && shown.code == code;
}

static void worksOn(int channel, bool fsk);
static RadioConfig &storedOf(int channel);

static void failurePass(const char *label)
{
    tick(10);
    poll(label);
}

// The setup of a lost chip ends there. It is repeated soon at first and then every
// 30 s, not on each pass, and the other radio works meanwhile.
static void failedInitRetries()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const bool fsk : {false, true})
        {
            auto &radio = radios[channel - 1];
            configure(fsk ? RF_MODE_G3RUH : RF_MODE_LoRa, fsk ? RF_SX1278 : RF_SX1262, false, true);
            init();
            radio.beginResult = fsk ? RADIOLIB_ERR_SPI_WRITE_FAILED : RADIOLIB_ERR_CHIP_NOT_FOUND;
            const unsigned receives = radio.receives, begins = radio.begins;
            assert(!initChannel(channel));
            // The chip answers, so its begin() is tried twice in both modes.
            unsigned tried = begins + 2;
            assert(radio.receives == receives && radio.begins == tried);
            for (const uint32_t wait : {1000u, 2000u, 5000u, 10000u})
            {
                const uint32_t failedAt = clockMs;
                while (clockMs - failedAt < wait - 10)
                    failurePass("waiting for the retry");
                assert(radio.begins == tried);
                failurePass("retry fails");
                tried += 2;
                assert(radio.begins == tried && radio.receives == receives);
            }
            if (radioCount == 2)
            {
                const int before = rxCallbacks;
                inject(3 - channel, fsk ? fixtureG3ruh(secondPacket) : prefixPacket(secondPacket), false);
                poll("the other radio receives");
                assert(rxCallbacks == before + 1);
            }
            radio.beginResult = 0;
            tick(29999);
            poll("before the next retry");
            assert(radio.begins == tried);
            tick(1);
            poll("retry succeeds");
            assert(radio.begins == tried + 1 && radio.receives == receives + 1);
            const int before = rxCallbacks;
            inject(channel, fsk ? fixtureG3ruh(secondPacket) : prefixPacket(secondPacket), false);
            poll("receives again");
            assert(rxCallbacks == before + 1);
        }
}

// RadioLib searches a silent SX126x for 10 s or more. Every setup asks the chip
// first, the one at the start too, so it stays short, and a retry finds the chip when
// it answers. The search for an SX127x is short and resets the chip, so it is always made.
static void silentChipRetry()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const int type : {RF_SX1262, RF_SX1278})
            for (const bool busy : {false, true})
            {
                if (busy && type == RF_SX1278)
                    continue; // No BUSY pin.
                auto &radio = radios[channel - 1];
                configure(RF_MODE_LoRa, type, false, true);
                radio.beginResult = -2;
                (busy ? radio.busy : radio.absent) = true;
                unsigned begins = radio.begins;
                const uint32_t start = clockMs;
                assert(!initChannel(channel));
                begins += type == RF_SX1278;
                assert(radio.begins == begins && clockMs - start <= 25);
                for (int retry = 0; retry < 3; retry++)
                {
                    tick(30000);
                    const uint32_t start = clockMs;
                    poll("no answer");
                    begins += type == RF_SX1278;
                    assert(radio.begins == begins && clockMs - start <= 25);
                }
                radio.busy = radio.absent = false;
                radio.beginResult = 0;
                tick(30000);
                poll("the chip answers");
                assert(radio.begins == begins + 1);
                const int before = rxCallbacks;
                inject(channel, prefixPacket(secondPacket), false);
                poll("receives again");
                assert(rxCallbacks == before + 1);
            }
}

// The wrong type fails and leaves a chip of the other reset level in reset. The
// right type then finds it, at once from the Web page or at the next retry.
static void correctedType()
{
    failuresExpected = true;
    struct Pair { int fitted, model, wrong; };
    for (const Pair &pair : {Pair{RF_SX1272, 1272, RF_SX1278}, Pair{RF_SX1272, 1272, RF_SX1262},
                             Pair{RF_SX1278, 1278, RF_SX1272}, Pair{RF_SX1278, 1278, RF_SX1262},
                             Pair{RF_SX1262, 1262, RF_SX1272}, Pair{RF_SX1262, 1262, RF_SX1278}})
        for (int channel = 1; channel <= radioCount; channel++)
            for (const bool web : {false, true})
            {
                auto &radio = radios[channel - 1];
                configure(RF_MODE_LoRa, pair.fitted, false, true);
                init();
                radio.fitted = pair.model;
                const auto setType = [&](int type) {
#ifdef RF2
                    if (channel == 2)
                        config.rf1.type = type;
                    else
#endif
                        config.rf.type = type;
                };
                setType(pair.wrong);
                assert(!initChannel(channel));
                tick(30000);
                poll("the wrong type fails again");
                setType(pair.fitted);
                if (web)
                    assert(initChannel(channel));
                else
                {
                    tick(30000);
                    poll("the right type");
                }
                worksOn(channel, false);
                radio.fitted = 0;
            }
}

static RadioConfig &storedOf(int channel)
{
#ifdef RF2
    if (channel == 2)
        return config.rf1;
#endif
    return config.rf;
}

// Counts the frames that a radio sends and the reports of RF1 about them.
struct Outcome
{
    int channel, before = txCallbacks;
    bool ended(bool sent) const
    {
        return !txBusy(channel) && (channel == 2 || (txCallbacks == before + 1 && lastTxSuccess == sent));
    }
    bool waits() const
    {
        return txBusy(channel) && !APRS_txUnderWay(channel) && txCallbacks == before;
    }
};

static void sendQueuedAt(int channel, uint32_t queuedMs)
{
    radios[channel - 1].tx.clear();
    std::string text = shortPacket;
#ifdef RF2
    if (channel == 2)
        return APRS_sendTNC2Pkt2(reinterpret_cast<uint8_t *>(text.data()), text.size(), queuedMs);
#endif
    APRS_sendTNC2Pkt(reinterpret_cast<uint8_t *>(text.data()), text.size(), queuedMs);
}

static void finishIfRf2(int channel)
{
#ifdef RF2
    if (channel == 2)
        finishRf2();
#endif
}

static void failRadio(int channel)
{
    radios[channel - 1].beginResult = -2;
    assert(!initChannel(channel));
}

// A radio that has failed for a while: its next setup comes after 30 s.
static void failForLong(int channel)
{
    for (int i = 0; i < 5; i++)
        failRadio(channel);
}

// A frame for a radio that failed waits for the next setup, but never longer than a
// packet may wait in the queue of taskAPRS.
static void failedRadioKeepsFrame()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const uint32_t start : {1000u, UINT32_MAX - 20000})
        {
            auto &radio = radios[channel - 1];
            RadioConfig &stored = storedOf(channel);
            configureLora(false);
            clockMs = start;
            init();

            // Some retries fail, the next one sends the frame, once.
            failRadio(channel);
            const Outcome kept{channel};
            sendQueuedAt(channel, clockMs);
            for (int pass = 0; pass < 4000; pass++)
                failurePass("waits");
            assert(kept.waits() && !sentOn(channel));
            tick(10000); // The retries came after 1, 3, 8 and 18 s, the next one after 48 s.
            radio.beginResult = 0;
            poll("set up and sent");
            assert(sentOn(channel));
            finishIfRf2(channel);
            assert(kept.ended(true));
            radio.tx.clear();
            for (int pass = 0; pass < 6100; pass++)
                failurePass("only once");
            assert(!sentOn(channel));

            // The age counts from the queue of taskAPRS.
            failForLong(channel);
            const Outcome old{channel};
            sendQueuedAt(channel, clockMs - 50000);
            tick(10000);
            poll("60 s old");
            assert(old.waits());
            tick(1);
            poll("too old");
            assert(old.ended(false) && !sentOn(channel));
            // The next one gets its own time.
            const Outcome next{channel};
            sendQueuedAt(channel, clockMs);
            poll("waits");
            assert(next.waits());

            // Switching the radio off drops it at once.
            stored.en = false;
            assert(initChannel(channel));
            poll("off");
            assert(next.ended(false) && !sentOn(channel));
            stored.en = true;

            // It was made for LoRa: another frequency is fine, another format is not.
            for (const bool sameFormat : {true, false})
            {
                radio.beginResult = -2;
                assert(!initChannel(channel));
                const Outcome changed{channel};
                sendQueuedAt(channel, clockMs);
                poll("waits");
                assert(changed.waits());
                radio.beginResult = 0;
                const RadioConfig first = stored;
                stored.freq += 0.1f;
                if (!sameFormat)
                    stored.ax25 = !stored.ax25;
                assert(initChannel(channel));
                poll("after the change");
                assert(sentOn(channel) == sameFormat);
                if (sameFormat)
                    finishIfRf2(channel);
                assert(changed.ended(sameFormat));
                stored = first;
            }

            // A radio without a permitted power does not get one by waiting.
            stored.power = 99;
            assert(!initChannel(channel) && APRS_radioStatus(channel).receiveOnly);
            failRadio(channel);
            const Outcome refused{channel};
            sendQueuedAt(channel, clockMs);
            poll("refused power");
            assert(refused.ended(false) && !sentOn(channel));
            stored.power = 10;
            radio.beginResult = 0;
            assert(initChannel(channel));
        }
}

// A header error after each start of the receiver comes before the frame in every pass.
// The frame must not wait for longer than its age limit, and the radio still works.
static void headerErrorStorm()
{
    for (int channel = 1; channel <= radioCount; channel++)
        for (const uint32_t start : {1000u, UINT32_MAX - 20000})
        {
            auto &radio = radios[channel - 1];
            configureLora(false);
            clockMs = start;
            init();
            radio.rx = {0x55};
            radio.readResult = RADIOLIB_ERR_CRC_MISMATCH;
            radio.onReceive = channel == 1 ? [] { fire(1, false); } : [] { fire(2, false); };
            fire(channel, false);
            const Outcome outcome{channel};
            const int heard = rxCallbacks;
            const uint32_t made = clockMs;
            sendQueuedAt(channel, made);
            while (clockMs - made < 60000)
            {
                tick(10);
                poll("storm");
                assert(txBusy(channel) && !sentOn(channel));
            }
            tick(10);
            poll("too old");
            assert(outcome.ended(false) && !sentOn(channel) && rxCallbacks == heard);

            // The end of the storm: the next frame goes out.
            radio.onReceive = nullptr;
            tick(10);
            poll("last error");
            radio.readResult = 0;
            const Outcome next{channel};
            sendQueuedAt(channel, clockMs);
            tick(10);
            poll("sent");
            assert(sentOn(channel));
            finishIfRf2(channel);
            assert(next.ended(true));
        }
}

// A chip that is lost during a transmit: the frame goes out once more after the setup.
static void lostInTransmit()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const bool chipWorks : {false, true})
            for (const bool twice : {false, true})
            {
                auto &radio = radios[channel - 1];
                static std::remove_reference_t<decltype(radio)> *dying;
                static bool started;
                started = false;
                configureLora(false);
                init();
                const Outcome outcome{channel};
                Bytes first;
                // The end of the frame is never reported.
                const auto fail = [&](bool afterSetup) {
                    radio.txResult = channel == 1 ? RADIOLIB_ERR_TX_TIMEOUT : 0;
                    if (!afterSetup)
                        radio.receiveResult = chipWorks ? 0 : -705;
                    else
                        dying = &radio;
                    radio.onReceive = [] {
                        // The setup still starts the receiver.
                        if (dying && std::exchange(started, !started))
                            dying->receiveResult = -705;
                    };
                    tick(10);
                    poll("starts");
                    assert(sentOn(channel));
                    radio.beginResult = chipWorks ? 0 : -2;
                    if (channel == 2)
                    {
                        tick(10000);
                        poll("times out");
                    }
                    radio.onReceive = nullptr;
                    dying = nullptr;
                    radio.txResult = radio.receiveResult = 0;
                    first = std::exchange(radio.tx, {});
                };
                sendQueuedAt(channel, clockMs);
                fail(false);
                if (chipWorks)
                {
                    // The frame may have gone out, and it would fail in the same way.
                    assert(outcome.ended(false));
                    failurePass("not again");
                    assert(!sentOn(channel));
                    continue;
                }
                assert(outcome.waits());
                failurePass("the setup fails");
                assert(outcome.waits() && !sentOn(channel));
                radio.beginResult = 0;
                tick(30000);
                if (twice)
                {
                    fail(true);
                    assert(outcome.ended(false));
                    radio.beginResult = 0;
                    tick(30000);
                    poll("not a third time");
                    assert(!sentOn(channel));
                }
                else
                {
                    poll("once more");
                    assert(radio.tx == first);
                    finishIfRf2(channel);
                    assert(outcome.ended(true));
                }
                // The next frame has both tries again.
                const Outcome next{channel};
                sendQueuedAt(channel, clockMs);
                fail(false);
                assert(next.waits());
                radio.beginResult = 0;
                failurePass("sent");
                assert(sentOn(channel));
                finishIfRf2(channel);
                assert(next.ended(true));
            }
}

// An AT session writes one value after the other. A radio that fails meanwhile is
// set up again with the settings of its last setup, not with half of the new ones.
static void retryDuringChange()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const bool worked : {false, true})
        {
            auto &radio = radios[channel - 1];
#ifdef RF2
            RadioConfig &stored = channel == 1 ? config.rf : config.rf1;
#else
            RadioConfig &stored = config.rf;
#endif
            configureLora(false);
            stored.power = 10;
            init();
            if (!worked)
            {
                radio.beginResult = -2;
                assert(!initChannel(channel));
                radio.beginResult = 0;
            }
            const RadioConfig bus = config.rf;
            settingsChange = true;
            stored.power = 12;
            stored.type = RF_SX1278;
            stored.nss_gpio = 99;
            stored.en = false;
            config.rf.sclk_gpio++;
            if (worked)
            {
                inject(channel, prefixPacket(secondPacket), false);
                radio.receiveResult = RADIOLIB_ERR_CHIP_NOT_FOUND;
                poll("frame delivered, rearm fails");
                radio.receiveResult = 0;
            }
            else
                tick(30000);
            const unsigned begins = radio.begins;
            poll("set up again");
            assert(radio.begins == begins + 1 && radio.power == 10);
            assert(APRS_radioStatus(channel).state == fw::radio::LinkState::Listening);
            assert(spiPins[0] == bus.sclk_gpio && spiPins[1] == bus.miso_gpio && spiPins[2] == bus.mosi_gpio);
            settingsChange = false;
        }
}

// A frame is encoded for what the chip has, not for settings on their way to it.
static void encodesForTheChip()
{
    for (int channel = 1; channel <= radioCount; channel++)
    {
#ifdef RF2
        RadioConfig &stored = channel == 1 ? config.rf : config.rf1;
#else
        RadioConfig &stored = config.rf;
#endif
        configure(RF_MODE_LoRa, RF_SX1262, false, false);
        init();
        settingsChange = true;
        stored.mode = RF_MODE_G3RUH;
        stored.ax25 = true;
        stored.en = false;
        sendFresh(channel, shortPacket);
        poll("sent as LoRa");
        assert(radios[channel - 1].tx == prefixPacket(shortPacket));
#ifdef RF2
        if (channel == 2)
            finishRf2();
#endif
        settingsChange = false;
        // The setup of the change brings the new format.
        stored.en = true;
        assert(initChannel(channel));
        sendFresh(channel, shortPacket);
        poll("sent as G3RUH");
        assert(sentOn(channel) && radios[channel - 1].tx != prefixPacket(shortPacket));
#ifdef RF2
        if (channel == 2)
            finishRf2();
#endif
    }
}

// startReceive() loses a chip that worked: the next pass sets it up.
static void failedRearm()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const int lost : {RADIOLIB_ERR_CHIP_NOT_FOUND, RADIOLIB_ERR_SPI_WRITE_FAILED, -705, -706, -707})
        {
            auto &radio = radios[channel - 1];
            configureLora(false);
            init();
            tick(60000);
            poll("reports of the pass before");
            tick(60000); // Both kinds of report are allowed again.
            const int before = rxCallbacks;
            inject(channel, prefixPacket(secondPacket), false);
            radio.receiveResult = lost;
            const unsigned begins = radio.begins, receives = radio.receives, logs = errorLogs;
            poll("frame delivered, rearm fails");
            assert(errorLogs == logs + 1); // No refused event next to it.
            const unsigned tries = triedTwice(lost) ? 2 : 1;
            assert(rxCallbacks == before + 1 && radio.begins == begins && radio.receives == receives + tries);
            sendFresh(channel, shortPacket); // Kept: the retry is due at once.
            radio.receiveResult = 0;
            poll("set up again");
            assert(radio.begins == begins + 1 && sentOn(channel));
#ifdef RF2
            if (channel == 2)
                finishRf2();
#endif
            // The setup itself cannot start the receiver: wait before the next one.
            radio.receiveResult = lost;
            assert(!initChannel(channel));
            for (int pass = 0; pass < 99; pass++)
                failurePass("waiting");
            assert(radio.begins == begins + 2);
            radio.receiveResult = 0;
            tick(30000);
            poll("retry");
            assert(radio.begins == begins + 3);
        }
}

// The chip is lost when the receive length is restored after a transmit.
static void failedRestore()
{
    failuresExpected = true;
    for (const int mode : {RF_MODE_G3RUH, RF_MODE_GFSK})
        for (const int type : {RF_SX1262, RF_SX1278})
            for (const bool fifo : {false, true})
            for (const int code : {-2, -705, -706, -707})
            {
                configure(mode, type, fifo, true);
                init();
                radios[0].fixedResult = type == RF_SX1278 ? RADIOLIB_ERR_SPI_WRITE_FAILED : code;
                radios[0].fixedSkip = 1; // The length of the frame.
                const unsigned receives = radios[0].receives, begins = radios[0].begins;
                sendFresh(1, secondPacket);
                poll("sent, restore fails");
                assert(sentOn(1) && lastTxSuccess && !ax25_stateTx);
                assert(radios[0].receives == receives && radios[0].begins == begins);
                radios[0].fixedResult = 0;
                poll("set up again");
                assert(radios[0].begins == begins + 1 && radios[0].receives == receives + 1);
            }
}

// RadioLib codes that a chip which works can give too, or that tell of a refused
// setting. See chipLost().
static const int doubtfulCodes[] = {-1, -4, -8, -9, -10, -12, -13, -17, -18, -19, -20, -23,
                                    -101, -102, -103, -104, -105, -106, -107, -703};

// Status of an SX126x or SX128x that did not do the last command. It can be that
// of an older command, so it counts when it comes twice.
static const int refusedCommand[] = {-705, -706, -707};

static void worksWith(int channel, const Bytes &frame)
{
    const int before = rxCallbacks;
    inject(channel, frame, false);
    poll("receives");
    assert(rxCallbacks == before + 1);
    sendFresh(channel, shortPacket);
    poll("transmits");
    assert(sentOn(channel));
#ifdef RF2
    if (channel == 2)
        finishRf2();
#endif
}

static void worksOn(int channel, bool fsk)
{
    worksWith(channel, fsk ? fixtureG3ruh(secondPacket) : prefixPacket(secondPacket));
}

// RadioLib ends a setup at the first error and leaves the rest of the chip at its
// reset values, maybe even the frequency. Such a radio neither receives nor
// transmits. It is set up again later, and one line is logged.
static void refusedSetting()
{
    std::vector<int> beginCodes(std::begin(doubtfulCodes), std::end(doubtfulCodes));
    beginCodes.insert(beginCodes.end(), std::begin(refusedCommand), std::end(refusedCommand));
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const bool fsk : {false, true})
            for (const int code : beginCodes)
            {
                auto &radio = radios[channel - 1];
                configure(fsk ? RF_MODE_G3RUH : RF_MODE_LoRa, fsk ? RF_SX1278 : RF_SX1262, false, true);
                init();
                tick(60000);
                init();
                poll("reports of the code before");
                tick(60000);
                init();
                errorLogs = 0;
                radio.beginResult = code;
                const unsigned receives = radio.receives;
                unsigned begins = radio.begins;
                assert(!initChannel(channel));
                failurePass("failed");
                // A refused power is tried again with one that every chip takes.
                const unsigned tries = code == RADIOLIB_ERR_INVALID_OUTPUT_POWER || triedTwice(code) ? 2 : 1;
                assert(radio.receives == receives && radio.begins == begins + tries && errorLogs == 1);
                begins = radio.begins;
                sendFresh(channel, shortPacket);
                poll("the frame waits");
                assert(!sentOn(channel) && txBusy(channel));
                tick(980);
                poll("before the retry");
                assert(radio.begins == begins);
                tick(10);
                poll("retry fails");
                assert(radio.receives == receives && radio.begins == begins + tries);
                radio.beginResult = 0;
                tick(2000);
                poll("retry succeeds");
                assert(sentOn(channel));
                finishIfRf2(channel);
                worksOn(channel, fsk);
            }
}

// A refused power is the one setting without which a radio may go on: the rest
// is then complete. It transmits only with a known power that is not above the
// one asked for, and receives in any case.
static void refusedPower()
{
    failuresExpected = true;
    constexpr int types[] = {RF_SX1272, RF_SX1273, RF_SX1276, RF_SX1278, RF_SX1279,
                             RF_SX1262, RF_SX1268, RF_SX1280, RF_SX1281, RF_SX1282};
    constexpr int models[] = {1272, 1273, 1276, 1278, 1279, 1262, 1268, 1280, 1281, 1282};
    for (int channel = 1; channel <= radioCount; channel++)
        for (size_t i = 0; i < std::size(types); i++)
            for (const bool fsk : {false, true})
                for (const int asked : {-20, -18, -10, -9, 0, 1, 2, 10, 13, 14, 17, 18, 19, 20, 21, 22, 23, 30})
                {
                    auto &radio = radios[channel - 1];
                    configure(fsk ? RF_MODE_GFSK : RF_MODE_LoRa, types[i], false, true);
                    init();
#ifdef RF2
                    if (channel == 2)
                        config.rf1.power = asked;
                    else
#endif
                        config.rf.power = asked;
                    tick(60000);
                    poll("reports of the power before");
                    tick(60000);
                    errorLogs = 0;
                    const bool taken = FakeRadio::takesPower(models[i], asked);
                    // An SX127x has a lower power for these. Never a higher one.
                    const int lower = i < 5 && asked > 20 ? 20 : i < 5 && asked > 17 ? 17 : 0;
                    const unsigned begins = radio.begins;
                    assert(initChannel(channel) == taken);
                    assert(radio.begins == begins + (taken ? 1 : 2) && radio.complete);
                    const int before = rxCallbacks;
                    failurePass("listening");
                    assert(errorLogs == (taken ? 0 : 1));
                    if (!fsk)
                    {
                        inject(channel, prefixPacket(secondPacket), false);
                        poll("receives");
                        assert(rxCallbacks == before + 1);
                    }
                    const int reported = txCallbacks;
                    sendFresh(channel, shortPacket);
                    poll("transmits or drops");
                    assert(sentOn(channel) == (taken || lower != 0));
                    if (channel == 1)
                        assert(txCallbacks == reported + 1 && lastTxSuccess == sentOn(1));
                    assert(radio.power == (taken ? asked : lower ? lower : 10));
                    assert(shows(channel, sentOn(channel) && channel == 2 ? fw::radio::LinkState::Transmitting
                                                                          : fw::radio::LinkState::Listening,
                                 !taken && !lower, taken || lower ? 0 : RADIOLIB_ERR_INVALID_OUTPUT_POWER));
#ifdef RF2
                    if (channel == 2 && sentOn(2) && radio.dio)
                        finishRf2();
                    else if (channel == 2 && sentOn(2))
                    { // Setup gives an SX128x in FSK no interrupt.
                        tick(60000);
                        poll("transmit times out");
                    }
#endif
                    assert(!txBusy(channel));
                    for (int pass = 0; pass < 4000; pass++)
                        failurePass("no retry");
                    assert(radio.begins == begins + (taken ? 1 : 2));
                }
}

static Bytes fskPacket(int mode)
{
    return mode == RF_MODE_G3RUH ? fixtureG3ruh(secondPacket) : transform(ax25Packet(secondPacket), false, false);
}

static void quietLog(const char *why)
{
    tick(60000);
    poll(why);
    tick(60000);
    errorLogs = 0;
}

// begin() has set the radio up, but a setter after it can still fail. A radio does
// not transmit with another modulation than the configured one, and one whose chip
// does not obey is set up again.
static void refusedSetter()
{
    using fw::radio::LinkState;
    failuresExpected = true;
    struct Setter { const char *name; bool modulation; };
    constexpr Setter setters[] = {{"sync", true}, {"crc", true}, {"shaping", true}, {"encoding", true},
                                  {"power", true}, {"limit", false}, {"boost", false}};
    for (int channel = 1; channel <= radioCount; channel++)
        for (const int type : {RF_SX1262, RF_SX1278})
            for (const int mode : {RF_MODE_G3RUH, RF_MODE_GFSK})
                for (const Setter &setter : setters)
                {
                    auto &radio = radios[channel - 1];
                    // Only SX127x GFSK already has the required CRC after begin().
                    const bool setUp = mode == RF_MODE_G3RUH || type == RF_SX1262 || strcmp(setter.name, "crc") != 0;
                    configure(mode, type, false, true);
                    init();
                    quietLog("reports of the case before");
                    radio.refuses = setter.name;

                    // A setting that the chip does not have.
                    radio.refusal = -103;
                    const unsigned begins = radio.begins;
                    const bool refused = setter.modulation && setUp;
                    assert(initChannel(channel) == !refused);
                    assert(shows(channel, LinkState::Listening, refused, refused ? -103 : 0));
                    failurePass("listening");
                    assert(errorLogs == (setUp ? 1 : 0));
                    inject(channel, fskPacket(mode), false);
                    const int before = rxCallbacks;
                    failurePass("receives");
                    assert(rxCallbacks == before + 1);
                    if (refused)
                    {
                        sendFresh(channel, shortPacket);
                        failurePass("dropped");
                        assert(!sentOn(channel) && !txBusy(channel) && radio.begins == begins + 1);
                    }

                    // One doubtful result is repeated and changes nothing.
                    quietLog("reports of the refusal");
                    radio.refusal = 0;
                    radio.refusedOnce = {type == RF_SX1278 ? -16 : -707};
                    assert(initChannel(channel));
                    worksWith(channel, fskPacket(mode));
                    assert(errorLogs == 0 || !setUp);
                    radio.refusedOnce = {};

                    // Two in a row: the chip does not obey.
                    quietLog("no reports");
                    radio.refusal = type == RF_SX1278 ? -16 : -707;
                    const bool lost = setUp && strcmp(setter.name, "boost") != 0;
                    radio.currentLimit = 0;
                    assert(initChannel(channel) == !lost);
                    // Each further setter could wait for seconds: they are left out.
                    assert((radio.currentLimit == 0) == (lost && strcmp(setter.name, "limit") != 0 &&
                                                         strcmp(setter.name, "power") != 0));
                    assert(shows(channel, lost ? LinkState::Failed : LinkState::Listening, false, lost ? radio.refusal : 0));
                    radio.refusal = 0;
                    radio.refuses = nullptr;
                    assert(initChannel(channel));
                    worksWith(channel, fskPacket(mode));
                }
}

// RF1 sets the modulation of an FSK frame just before it sends it. When that fails
// the frame is reported as not sent, and the radio listens again.
static void refusedFrameSetter()
{
    failuresExpected = true;
    for (const int type : {RF_SX1262, RF_SX1278})
        for (const int mode : {RF_MODE_G3RUH, RF_MODE_GFSK})
            for (const char *name : {"sync", "crc", "fixed"})
            {
                auto &radio = radios[0];
                configure(mode, type, false, true);
                init();
                quietLog("reports of the case before");
                radio.refuses = name;
                for (const bool once : {true, false})
                {
                    const OneError code{type == RF_SX1278 ? -16 : -707};
                    radio.refusedOnce = once ? code : OneError{-103};
                    if (strcmp(name, "fixed") == 0)
                        radio.fixedOnce = radio.refusedOnce;
                    const int reported = txCallbacks;
                    const unsigned begins = radio.begins;
                    sendFresh(1, shortPacket);
                    failurePass("sends or refuses");
                    assert(sentOn(1) == once && txCallbacks == reported + 1 && lastTxSuccess == once);
                    assert(!ax25_stateTx && radio.begins == begins);
                    failurePass("logs");
                    assert(errorLogs == (once ? 0 : 1));
                    assert(shows(1, fw::radio::LinkState::Listening, false, 0));
                }
                radio.refuses = nullptr;
                worksWith(1, fskPacket(mode));
            }
}

// Without the FIFO worker an SX127x could neither receive nor give the receiver
// free for a transmit. No memory for it ends the setup like a lost chip.
static void fifoWorkerMissing()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const int mode : {RF_MODE_G3RUH, RF_MODE_GFSK})
        {
            auto &radio = radios[channel - 1];
            configureLora(false); // Ends the worker of the case before.
            init();
            tick(60000);
            poll("reports of the case before");
            tick(60000);
            const RadioConfig first = config.rf;
            configure(mode, RF_SX1278, true, true);
            if (channel == 2)
                config.rf = first; // Only the radio under test has the worker.
            errorLogs = 0;
            noTaskMemory = true;
            const unsigned receives = radio.receives, begins = radio.begins;
            assert(!initChannel(channel));
            failurePass("failed");
            assert(radio.receives == receives && radio.begins == begins + 1 && errorLogs == 1);
            sendFresh(channel, shortPacket);
            poll("the frame waits");
            assert(!sentOn(channel) && txBusy(channel));
            tick(30000);
            poll("retry fails");
            assert(radio.receives == receives && radio.begins == begins + 2);
            noTaskMemory = false;
            tick(30000);
            poll("retry succeeds");
            assert(radio.receives >= receives + 1 && radio.begins == begins + 3);
            if (channel == 2 && sentOn(channel))
                finishIfRf2(channel); // It had waited for exactly 60 s.
            if (mode == RF_MODE_G3RUH)
            {
                const int before = rxCallbacks;
                inject(channel, fixtureG3ruh(secondPacket), true);
                poll("receives through the worker");
                assert(rxCallbacks == before + 1);
            }
            sendFresh(channel, shortPacket);
            poll("transmits");
            assert(sentOn(channel));
#ifdef RF2
            if (channel == 2)
                finishRf2();
#endif
        }
}

// The same codes from startReceive(): the radio listens as if it had started.
static void doubtfulRearm()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const int code : doubtfulCodes)
        {
            auto &radio = radios[channel - 1];
            configureLora(false);
            init();
            tick(60000);
            poll("reports of the code before");
            tick(60000);
            errorLogs = 0;
            const unsigned begins = radio.begins;
            radio.receiveResult = code;
            worksOn(channel, false);
            worksOn(channel, false);
            assert(radio.begins == begins && errorLogs == 1);
            assert(initChannel(channel)); // The setup itself went well.
            worksOn(channel, false);
            assert(radio.begins == begins + 1);
            radio.receiveResult = 0;
        }
}

// The same codes when RF1 restores the receive length: it listens again.
static void doubtfulRestore()
{
    failuresExpected = true;
    for (const int mode : {RF_MODE_G3RUH, RF_MODE_GFSK})
        for (const int type : {RF_SX1262, RF_SX1278})
            for (const int code : doubtfulCodes)
            {
                configure(mode, type, false, true);
                init();
                radios[0].fixedResult = code;
                radios[0].fixedSkip = 1;
                const unsigned receives = radios[0].receives, begins = radios[0].begins;
                sendFresh(1, secondPacket);
                poll("sent, restore in doubt");
                assert(sentOn(1) && lastTxSuccess && !ax25_stateTx);
                assert(radios[0].receives == receives + 1 && radios[0].begins == begins);
                radios[0].fixedResult = 0;
                failurePass("listening");
                assert(radios[0].begins == begins);
            }
}

// RadioLib checks an SX127x register against the clock. A task stall can make it
// give SPI_WRITE_FAILED for a chip that works, and an SX126x can still show the
// status of an older command. One such result changes nothing: no failure, no
// log line, and a setup still reports success.
static void oneErrorIsRepeated()
{
    for (int channel = 1; channel <= radioCount; channel++)
        for (const bool fsk : {false, true})
        for (const int code : {-2, -16, -705, -706, -707})
        {
            const OneError slow{code};
            auto &radio = radios[channel - 1];
            configure(fsk ? RF_MODE_G3RUH : RF_MODE_LoRa, code == -16 ? RF_SX1278 : RF_SX1262, false, true);
            init();
            radio.beginOnce = slow;
            unsigned begins = radio.begins;
            assert(initChannel(channel) && radio.begins == begins + 2);
            worksOn(channel, fsk);
            radio.receiveOnce = slow;
            begins = radio.begins;
            assert(initChannel(channel) && radio.begins == begins + 1);
            worksOn(channel, fsk);
            radio.receiveOnce = slow; // In the rearm after the frame.
            worksOn(channel, fsk);
            assert(radio.begins == begins + 1 && radio.receiveOnce.code == 0);
        }
    // The receive length after an RF1 transmit.
    for (const int mode : {RF_MODE_G3RUH, RF_MODE_GFSK})
    for (const int code : {-16, -705, -706, -707})
    {
        auto &radio = radios[0];
        configure(mode, code == -16 ? RF_SX1278 : RF_SX1262, false, true);
        init();
        radio.fixedOnce = {code, 1}; // Skip the length of the frame.
        const unsigned begins = radio.begins, receives = radio.receives;
        sendFresh(1, shortPacket);
        poll("transmits");
        failurePass("listening");
        assert(sentOn(1) && radio.begins == begins && radio.receives == receives + 1);
        assert(radio.fixedOnce.code == 0 &&
               radio.fixedLength == (code == -16 ? RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK : RADIOLIB_SX126X_MAX_PACKET_LENGTH));
    }
    assert(errorLogs == 0);
}

// A chip that lost its supply says nothing by itself. The poll asks it: twice before
// it sets the radio up again, and never while the radio does something.
static void quietChipIsChecked()
{
    using fw::radio::LinkState;
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const int type : {RF_SX1262, RF_SX1278})
        {
            auto &radio = radios[channel - 1];
            configure(RF_MODE_LoRa, type, false, true);
            init();
            unsigned begins = radio.begins, checks = radio.checks;
            poll("just armed");
            assert(radio.checks == checks);
            tick(5000);
            poll("asks once");
            poll("not again");
            assert(radio.checks == checks + 1 && radio.begins == begins);
            tick(5000);
            radio.checkOnce = {-707};
            poll("one wrong answer");
            assert(radio.checks == checks + 3 && radio.begins == begins);
            // Setup in the same pass.
            tick(5000);
            radio.checkOnce = {};
            radio.checkResult = -707;
            poll("lost");
            assert(radio.begins == begins + 1 && shows(channel, LinkState::Listening, false, 0));
            // The same before a frame: it goes out after the setup.
            sendFresh(channel, shortPacket);
            begins = radio.begins;
            poll("lost before a frame");
            assert(radio.begins == begins + 1 && sentOn(channel));
            radio.checkResult = 0;
            // On air and with a frame to read the chip is left alone.
            checks = radio.checks;
            if (channel == 2)
            {
                tick(6000);
                poll("on air");
                assert(radio.checks == checks);
                fire(2, false);
                poll("sent");
            }
            tick(6000);
            inject(channel, prefixPacket(shortPacket), false);
            poll("reads a frame");
            assert(radio.checks == checks && lastBody.size() > 0);
            // A chip that does not come back is tried every 30 s in the end, not every 5 s.
            tick(5000);
            radio.checkResult = -2;
            radio.beginResult = -2;
            radio.absent = true;
            begins = radio.begins;
            poll("gone");
            assert(radio.begins <= begins + 1 && shows(channel, LinkState::Failed, false, -2));
            poll("set up at once");
            for (const uint32_t wait : {1000u, 2000u, 5000u, 10000u})
            {
                tick(wait);
                poll("still gone");
            }
            assert(shows(channel, LinkState::Failed, false, -2));
            begins = radio.begins;
            tick(29000);
            poll("waits");
            assert(radio.begins == begins);
            radio.beginResult = radio.checkResult = 0;
            radio.absent = false;
            tick(1000);
            poll("back");
            assert(shows(channel, LinkState::Listening, false, 0));
        }
}

// The first failure is logged at once, repeated ones at most once a minute.
static void failureLogs()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
    {
        configureLora(false);
        init();
        errorLogs = 0;
        radios[channel - 1].beginResult = -2;
        assert(!initChannel(channel));
        poll("first failure");
        assert(errorLogs == 1);
        for (int minute = 1; minute <= 5; minute++)
        {
            for (int pass = 0; pass < 6000; pass++)
                failurePass("failed");
            assert(errorLogs >= unsigned(minute) && errorLogs <= unsigned(minute) + 1);
        }
        radios[channel - 1].beginResult = 0;
        tick(60000);
        poll("works again");
        tick(60000);
        poll("the last failures are reported");
        const unsigned logs = errorLogs;
        tick(60000);
        poll("quiet");
        assert(errorLogs == logs);
    }
}

// Each radio is set up again after 900 s (60 s in G3RUH mode) without a frame.
// The deadline is inclusive and holds across the wrap of the clock.
static void receiveDeadline()
{
    for (const int mode : {RF_MODE_LoRa, RF_MODE_G3RUH})
        for (int channel = 1; channel <= radioCount; channel++)
        {
            clockMs = UINT32_MAX - 1000;
            configure(mode, RF_SX1262, false, true);
            if (radioCount == 2)
                storedOf(3 - channel).en = false; // Its setup takes time, too.
            init();
            const auto &radio = radios[channel - 1];
            const unsigned before = radio.receives;
            tick(mode == RF_MODE_G3RUH ? 59999 : 899999);
            poll("before the deadline");
            assert(radio.receives == before);
            tick(1);
            poll("at the deadline");
            assert(radio.receives == before + 1);
        }
}

// The setup at the end of the listen window would end a reception. It waits for the
// frame, never for longer than the frame limit.
static void setupWaitsForReception()
{
    constexpr int preamble = static_cast<int>(fw::radio::Reception::Preamble);
    constexpr int header = static_cast<int>(fw::radio::Reception::Header);
    for (int channel = 1; channel <= radioCount; channel++)
    {
        configureLora(false);
        if (radioCount == 2)
            storedOf(3 - channel).en = false; // Its setup takes time, too.
        init();
        auto &radio = radios[channel - 1];
#ifdef RF2
        const auto &rf = channel == 2 ? config.rf1 : config.rf;
#else
        const auto &rf = config.rf;
#endif
        const uint32_t frameMs = fw::radio::rxFrameLimitMs(rf.sf, rf.bw, rf.preamble);

        // The frame is delivered, and its receiver start begins a new window.
        tick(fw::radio::rxListenWindowMs);
        radio.reception = header;
        unsigned begins = radio.begins;
        const int before = rxCallbacks;
        poll("reception at the deadline");
        tick(500);
        poll("still receiving");
        assert(radio.begins == begins);
        radio.reception = 0;
        inject(channel, prefixPacket(secondPacket), false);
        poll("frame received");
        poll("new window");
        assert(rxCallbacks == before + 1 && radio.begins == begins);

        // A header whose frame never ends.
        tick(fw::radio::rxListenWindowMs);
        radio.reception = header;
        radio.receptionClears = 0;
        poll("reception at the deadline");
        tick(frameMs - 1);
        poll("still receiving");
        assert(radio.begins == begins);
        tick(1);
        poll("reception given up");
        assert(radio.begins == begins + 1 && radio.receptionClears == 1);

        // A preamble that comes back again and again does not block for good either.
        tick(fw::radio::rxListenWindowMs);
        begins = radio.begins;
        for (uint32_t waited = 0; radio.begins == begins; waited += 100)
        {
            assert(waited <= frameMs);
            radio.reception = preamble;
            poll("preamble again");
            tick(100);
        }
        radio.reception = 0;
    }
}

// A queued frame is sent at the deadline, not delayed by a new setup.
static void queuedFrameAtDeadline()
{
    configureLora(false);
    init();
    tick(900001);
    for (int channel = 1; channel <= radioCount; channel++)
        sendFresh(channel, shortPacket);
    const unsigned before = radios[0].receives;
#ifdef RF2
    const unsigned before2 = radios[1].receives;
#endif
    poll("queued at the deadline");
    assert(sentOn(1) && txCallbacks == 1);
    assert(radios[0].receives == before + 1); // Only the rearm after the transmit.
#ifdef RF2
    assert(sentOn(2) && radios[1].receives == before2);
    tick(20); // On air past the old deadline as well.
    poll("RF2 on air");
    assert(APRS_rf2TxBusy());
    finishRf2();
    assert(radios[1].receives == before2 + 1);
#endif
}

// A frame that completed before the deadline pass is delivered. Its rearm
// restarts the window, so the radio is not set up again.
static void readyFrameAtDeadline()
{
    for (int channel = 1; channel <= radioCount; channel++)
    {
        configureLora(false);
        init();
        tick(900001);
        inject(channel, prefixPacket(secondPacket), false);
        const unsigned before = radios[channel - 1].receives;
        poll("ready at the deadline");
        assert(rxCallbacks == channel && radios[channel - 1].receives == before + 1);
        poll("next pass");
        assert(radios[channel - 1].receives == before + 1);
    }
}

// A radio that does not exist yet is set up by the poll, which then sends the
// queued frame in the same pass. RF2 accepts a frame only once the poll has seen
// that it is enabled.
static void enableCreatesRadio()
{
    configureLora(false);
    enable(false);
    init();
    sendFresh(1, shortPacket);
    enable(true);
#ifdef RF2
    sendFresh(2, secondPacket);
    assert(!txBusy(2));
#endif
    poll("create and send");
    assert(sentOn(1) && txCallbacks == 1);
#ifdef RF2
    assert(!sentOn(2));
    sendFresh(2, secondPacket);
    poll("send");
    assert(sentOn(2));
    finishRf2();
#endif
}

// Disabling a radio drops its queued frame and the CAD wait. Nothing old is
// sent after it is enabled again, and a later save finds the radio free.
static void disableDuringCadWait()
{
    configureLora(true);
    init();
    sendFresh(1, secondPacket);
    poll("reference");
    const Bytes expected = radios[0].tx;
    txCallbacks = 0;
    for (auto &radio : radios)
        radio.cadResult = RADIOLIB_LORA_DETECTED;
    sendFresh(1, shortPacket);
#ifdef RF2
    sendFresh(2, shortPacket);
#endif
    poll("channel busy");
    enable(false);
    poll("disabled");
    assert(!ax25_stateTx && !sentOn(1));
    assert(txCallbacks == 1 && !lastTxSuccess && txStateInCallback);
    assert(tx_getchar() == -1);
#ifdef RF2
    assert(!APRS_rf2TxBusy());
#endif
    poll("still disabled");
    assert(txCallbacks == 1); // One result per frame.
    tick(5000);
    enable(true);
    poll("enabled again");
    assert(!sentOn(1) && txCallbacks == 1);
    for (int channel = 1; channel <= radioCount; channel++)
        sendFresh(channel, secondPacket);
    poll("a new frame gets a full wait");
    assert(ax25_stateTx && !sentOn(1));
#ifdef RF2
    assert(!sentOn(2) && APRS_rf2TxBusy());
#endif
    for (auto &radio : radios)
        radio.cadResult = RADIOLIB_CHANNEL_FREE;
    tick(3000);
    poll("only the new frame is sent");
    assert(sentOn(1) && radios[0].tx == expected);
}

// Disabling a radio, for example by AT+RF_EN=0, puts its chip to sleep in the
// next pass and only once. Enabling it sets it up again.
static void disableSleeps()
{
    for (int channel = 1; channel <= radioCount; channel++)
        for (const bool fifo : {false, true})
        {
            auto &radio = radios[channel - 1];
            configure(fifo ? RF_MODE_G3RUH : RF_MODE_LoRa, RF_SX1278, fifo, true);
            init();
            const auto setEnabled = [&](bool on) {
#ifdef RF2
                if (channel == 2)
                    config.rf1.en = on;
                else
#endif
                    config.rf.en = on;
            };
            const unsigned sleeps = radio.sleeps, begins = radio.begins;
            const unsigned other = radios[2 - channel].sleeps;
            inject(channel, fifo ? fixtureG3ruh(secondPacket) : prefixPacket(secondPacket), fifo);
            const int before = rxCallbacks;
            setEnabled(false);
            poll("disabled");
            assert(radio.sleeps == sleeps + 1 && rxCallbacks == before);
            for (int pass = 0; pass < 10; pass++)
                failurePass("still disabled");
            assert(radio.sleeps == sleeps + 1 && radio.begins == begins);
            assert(radios[2 - channel].sleeps == other);
            setEnabled(true);
            poll("enabled again");
            assert(radio.begins == begins + 1);
            radio.fifoOffset = 0;
            inject(channel, fifo ? fixtureG3ruh(secondPacket) : prefixPacket(secondPacket), fifo);
            poll("receives again");
            assert(rxCallbacks == before + 1);
        }
    assert(errorLogs == 0);
}

// A failed radio is put to sleep too, and not tried again.
static void disableEndsRetries()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
    {
        auto &radio = radios[channel - 1];
        configureLora(false);
        init();
        radio.beginResult = -2;
        assert(!initChannel(channel));
        const unsigned begins = radio.begins;
        enable(false);
        poll("disabled");
        tick(30000);
        poll("no retry");
        assert(radio.begins == begins);
        radio.beginResult = 0;
    }
}

#ifdef RF2
// RF2 is asleep only after the frame on air has ended, by TX done or by time.
static void rf2DisableOnAir()
{
    for (const bool done : {true, false})
    {
        configureLora(false);
        init();
        sendFresh(2, shortPacket);
        poll("start");
        assert(sentOn(2));
        const unsigned sleeps = radios[1].sleeps;
        config.rf1.en = false;
        for (int pass = 0; pass < 10; pass++)
            failurePass("on air");
        assert(radios[1].sleeps == sleeps && APRS_rf2TxBusy());
        if (done)
            fire(2, false);
        else
            tick(30001);
        poll("the frame ends");
        assert(radios[1].sleeps == sleeps + 1 && !APRS_rf2TxBusy());
        poll("asleep");
        assert(radios[1].sleeps == sleeps + 1);
    }
}
#endif

// A chip that dies in a scan must not hold the poll. The frame is tried without a
// scan, as after any scan that failed, and the next receiver start finds the fault.
static void silentScan()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const int type : {RF_SX1262, RF_SX1278})
        {
            auto &radio = radios[channel - 1];
            configure(RF_MODE_LoRa, type, false, true);
            RadioConfig *settings = &config.rf;
#ifdef RF2
            if (channel == 2)
                settings = &config.rf1;
#endif
            settings->cad = true;
            settings->sf = 12;
            settings->bw = 125;
            init();
            // Not set up again: the chip still has SF12, and so has the limit.
            settings->sf = 7;
            settings->bw = 500;
            sendFresh(channel, shortPacket);
            radio.silentCad = true;
            radio.txResult = -705;
            radio.receiveResult = -705;
            const uint32_t start = clockMs;
            const int results = txCallbacks;
            poll("dies in the scan");
            assert(clockMs - start >= 534 && clockMs - start <= 540);
            failurePass("failed");
            poll("reports the failure");
            assert(errorLogs > 0);
            // The frame waits for the setup that brings the chip back.
            assert(txCallbacks == results && txBusy(channel));
            radio.silentCad = false;
            radio.txResult = radio.receiveResult = 0;
            settings->cad = false;
            assert(initChannel(channel));
            poll("sent");
            finishIfRf2(channel);
            assert(!txBusy(channel) && (channel == 2 || (txCallbacks == results + 1 && lastTxSuccess)));
        }
}

// What the web page reads. It never takes a lock, so it answers during a setup too.
static void shownStatus()
{
    using fw::radio::LinkState;
    failuresExpected = true;
    for (const int channel : {0, 1, 2, 3, 255})
        assert(shows(channel, LinkState::Off, false, 0));
    for (int channel = 1; channel <= radioCount; channel++)
    {
        auto &radio = radios[channel - 1];
        configureLora(false);
        init();
        assert(shows(channel, LinkState::Listening, false, 0));
        assert(shows(0, LinkState::Off, false, 0) && shows(3, LinkState::Off, false, 0));
        radio.receiveResult = -1; // Reported in the log, but the radio works.
        worksOn(channel, false);
        assert(shows(channel, LinkState::Listening, false, 0));
        radio.receiveResult = 0;
        for (const int code : {-2, -707})
        {
            radio.beginResult = code;
            assert(!initChannel(channel));
            assert(shows(channel, LinkState::Failed, false, code));
        }
        radio.beginResult = 0;
        config.rf.power = 30;
#ifdef RF2
        config.rf1.power = 30;
#endif
        assert(!initChannel(channel));
        assert(shows(channel, LinkState::Listening, true, RADIOLIB_ERR_INVALID_OUTPUT_POWER));
        assert(shows(3 - channel, radioCount == 2 ? LinkState::Listening : LinkState::Off, false, 0));
        enable(false);
        poll("disabled");
        assert(shows(channel, LinkState::Off, false, 0));
    }
}

static void cadIsLoraOnly()
{
    configureLora(true);
    config.rf.mode = RF_MODE_G3RUH;
#ifdef RF2
    config.rf1.mode = RF_MODE_G3RUH;
#endif
    for (auto &radio : radios)
        radio.cadResult = RADIOLIB_LORA_DETECTED;
    init();
    for (int channel = 1; channel <= radioCount; channel++)
    {
        sendFresh(channel, shortPacket);
        poll("no scan in FSK mode");
        assert(sentOn(channel));
    }
}

// taskAPRS reads ax25_stateTx to see whether RF1 is free. It must stay set
// until the callback has seen the result.
static void txStateDuringCallback()
{
    configureLora(false);
    init();
    for (const int result : {0, -7})
    {
        radios[0].txResult = result;
        send(1, shortPacket);
        poll("transmit");
        assert(txStateInCallback && !ax25_stateTx);
    }
}

static unsigned halCalls(int channel)
{
    const auto &r = radios[channel - 1];
    return r.receives + r.begins + r.scans + r.checks + r.sleeps + r.fifoAdds + r.tx.size();
}

// Ends a rest while the interrupt pins of the radios have this level.
static void resumeWith(bool rf1Pin, bool rf2Pin = false)
{
    radios[0].irqPin = rf1Pin;
    radios[1].irqPin = rf2Pin;
    APRS_resume();
    radios[0].irqPin = radios[1].irqPin = -1;
}

static bool isState(int channel, fw::radio::LinkState state) { return APRS_radioStatus(channel).state == state; }

#if CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND
static std::vector<int> keptPins;
int gpio_sleep_sel_dis(gpio_num_t pin)
{
    keptPins.push_back(pin);
    return 0;
}

// A C3 or C6 lets its pins float in a light sleep, but not those that a chip obeys.
static void restKeepsPins()
{
    for (const RadioRest level : {RadioRest::Hold, RadioRest::Asleep})
    {
        configureLora(false);
        init();
        assert(keptPins.empty());
        assert(APRS_rest(level) == RestAnswer::Resting);
        std::sort(keptPins.begin(), keptPins.end());
        assert((keptPins == std::vector<int>{3, 15, 21, 23, 25, 26, 27}));
        keptPins.clear();
        resumeWith(false);
        poll("goes on");
    }
}
#endif

// Nothing reaches a chip in a rest, whoever calls.
static void restKeepsQuiet()
{
    using fw::radio::LinkState;
    for (const RadioRest level : {RadioRest::Hold, RadioRest::Asleep})
        for (const uint32_t start : {1000u, UINT32_MAX - 3000})
        {
            configureLora(false);
            clockMs = start;
            init();
            assert(APRS_rest(level) == RestAnswer::Resting && APRS_radioResting());
            assert(APRS_rest(level) == RestAnswer::Resting);
            unsigned calls[2];
            for (int channel = 1; channel <= radioCount; channel++)
            {
                assert(radios[channel - 1].sleeps == (level == RadioRest::Asleep ? 1 : 0));
                assert(isState(channel, level == RadioRest::Asleep ? LinkState::Off : LinkState::Listening));
                sendFresh(channel, shortPacket);
                calls[channel - 1] = halCalls(channel);
            }
            // The answer stays, whatever comes later.
            assert(APRS_rest(level) == RestAnswer::Resting && APRS_rest(RadioRest::Hold) == RestAnswer::Resting);
            for (int pass = 0; pass < 700; pass++)
            {
                tick(100); // Past the check, the end of the listen window and a retry.
                assert(!APRS_poll());
            }
            for (int channel = 1; channel <= radioCount; channel++)
                assert(!initChannel(channel) && halCalls(channel) == calls[channel - 1]);
            resumeWith(false);
            assert(!APRS_radioResting());
            // The frame has become too old in the rest.
            poll("after the rest");
            for (int channel = 1; channel <= radioCount; channel++)
            {
                assert(!sentOn(channel) && !txBusy(channel) && isState(channel, LinkState::Listening));
                worksOn(channel, false);
                radios[channel - 1].sleeps = 0;
            }
        }
}

// The pin that a received frame raises, also where the other one goes to the chip, too.
static void wakePins()
{
    const auto bits = [](int first, [[maybe_unused]] int second) {
#ifdef RF2
        return 1ull << first | 1ull << second;
#else
        return 1ull << first;
#endif
    };
    const struct { int mode, type; bool fifo; uint64_t pins; } cases[] = {
        {RF_MODE_LoRa, RF_SX1262, false, bits(1, 22)},
        {RF_MODE_LoRa, RF_SX1278, false, bits(4, 24)},
        {RF_MODE_LoRa, RF_SX1278, true, bits(4, 24)}, // The BPF has both pins.
        {RF_MODE_GFSK, RF_SX1278, true, bits(1, 22)},
        {RF_MODE_GFSK, RF_SX1278, false, bits(4, 24)},
        {RF_MODE_G3RUH, RF_SX1262, false, 0}, // Noise looks like a frame.
        {RF_MODE_G3RUH, RF_SX1278, true, 0},
    };
    for (const auto &c : cases)
    {
        configure(c.mode, c.type, c.fifo, true);
        init();
        assert(APRS_rest(RadioRest::Hold) == RestAnswer::Resting && APRS_wakePins() == c.pins);
        assert(APRS_rest(RadioRest::Asleep) == RestAnswer::Resting && !APRS_wakePins());
        resumeWith(false);
        poll("goes on");
    }
    // A radio that has failed or is off wakes nobody.
    failuresExpected = true;
    configureLora(false);
    init();
    for (auto &radio : radios)
        radio.absent = true;
    for (int channel = 1; channel <= radioCount; channel++)
        assert(!initChannel(channel) && isState(channel, fw::radio::LinkState::Failed));
    assert(!APRS_wakePins());
    for (auto &radio : radios)
        radio.absent = false;
    enable(false);
    initChannel(1);
#ifdef RF2
    initChannel(2);
#endif
    poll("off");
    assert(!APRS_wakePins());
}

// One setup after a sleep, with the settings that came in the meantime. The same
// after a hold in which the settings changed.
static void restTakesSettings()
{
    for (const RadioRest level : {RadioRest::Hold, RadioRest::Asleep})
        for (const bool changed : {false, true})
            for (int channel = 1; channel <= radioCount; channel++)
            {
                auto &radio = radios[channel - 1];
                configureLora(false);
                init();
                const unsigned begins = radio.begins, sleeps = radio.sleeps;
                assert(APRS_rest(level) == RestAnswer::Resting);
                if (changed)
                {
                    storedOf(channel).power = 5;
                    assert(!initChannel(channel));
                }
                resumeWith(false);
                poll("first pass");
                poll("second pass");
                const bool setUp = changed || level == RadioRest::Asleep;
                assert(radio.begins == begins + setUp && (!changed || radio.power == 5));
                worksOn(channel, false);
                // Switched off in the rest: it ends asleep and stays so.
                assert(APRS_rest(level) == RestAnswer::Resting);
                storedOf(channel).en = false;
                assert(!initChannel(channel));
                resumeWith(false);
                poll("off");
                assert(radio.sleeps > sleeps && isState(channel, fw::radio::LinkState::Off));
                const unsigned calls = halCalls(channel);
                assert(APRS_rest(RadioRest::Asleep) == RestAnswer::Resting);
                resumeWith(false);
                poll("still off");
                assert(halCalls(channel) == calls);
            }
}

// A chip that does not obey on the way to sleep, or that has lost its supply in a rest,
// is asked before a search of 10 s and more. The other radio does not wait for it.
static void restLosesChip()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
        for (const bool before : {false, true})
        {
            auto &radio = radios[channel - 1];
            configureLora(false);
            init();
            tick(60000);
            poll("reports of the case before");
            tick(60000);
            init();
            errorLogs = 0;
            radio.absent = before;
            assert(APRS_rest(RadioRest::Asleep) == RestAnswer::Resting);
            radio.absent = true;
            resumeWith(false);
            const unsigned begins = radio.begins;
            const uint32_t start = clockMs;
            poll("asks");
            assert(radio.begins == begins && clockMs - start <= 25 && isState(channel, fw::radio::LinkState::Failed));
            assert(errorLogs == 1);
            if (radioCount == 2)
                worksOn(3 - channel, false);
            radio.absent = false;
            tick(1000);
            poll("back");
            worksOn(channel, false);
            // It did not obey, but it is there again after the rest: only reported.
            tick(60000);
            poll("reports before");
            errorLogs = 0;
            radio.absent = true;
            assert(APRS_rest(RadioRest::Asleep) == RestAnswer::Resting);
            radio.absent = false;
            resumeWith(false);
            poll("goes on");
            assert(errorLogs == 1 && isState(channel, fw::radio::LinkState::Listening));
            // Settings for a chip that is gone: asked as well.
            radio.absent = true;
            const unsigned tried = radio.begins;
            assert(!initChannel(channel) && radio.begins == tried);
            radio.absent = false;
        }
}

// Each refusal leaves both radios as they were.
static void restRefused()
{
    for (const RadioRest level : {RadioRest::Hold, RadioRest::Asleep})
        for (int channel = 1; channel <= radioCount; channel++)
        {
            const auto refused = [&](RestAnswer answer) {
                assert(APRS_rest(level) == answer && !APRS_radioResting());
                for (int other = 1; other <= radioCount; other++)
                    assert(radios[other - 1].sleeps == 0 && !isState(other, fw::radio::LinkState::Off));
            };
            configureLora(true);
            for (auto &radio : radios)
                radio.sleeps = 0;
            init();
            // Handed over, and then waiting for a free channel.
            radios[channel - 1].cadResult = RADIOLIB_LORA_DETECTED;
            sendFresh(channel, shortPacket);
            refused(RestAnswer::OnAir);
            poll("busy channel");
            refused(RestAnswer::OnAir);
            radios[channel - 1].cadResult = RADIOLIB_CHANNEL_FREE;
            while (!sentOn(channel))
            {
                tick(100);
                poll("sends");
            }
#ifdef RF2
            if (channel == 2)
            {
                // Its end, already reported, must not get lost in the question.
                refused(RestAnswer::OnAir);
                fire(2, false);
                refused(RestAnswer::OnAir);
                poll("TX done");
                assert(!APRS_rf2TxBusy());
            }
#endif
            const int before = rxCallbacks;
            inject(channel, prefixPacket(secondPacket), false);
            refused(RestAnswer::Receiving);
            poll("reads it");
            assert(rxCallbacks == before + 1);
            for (const SemaphoreHandle_t lock : {radioMutex, fifoMutex})
            {
                taskId = 7;
                assert(xSemaphoreTakeRecursive(lock, 0));
                taskId = 0;
                refused(RestAnswer::Busy);
                taskId = 7;
                xSemaphoreGiveRecursive(lock);
                taskId = 0;
            }
            assert(APRS_rest(level) == RestAnswer::Resting);
            assert(radioMutex->owner == -1 && fifoMutex->owner == -1);
            resumeWith(false);
            poll("goes on");
            for (auto &radio : radios)
                radio.sleeps = 0;
        }
}

// Bytes in the FIFO of an SX127x: the worker reads them before a rest and touches
// nothing in one.
static void restWithFifoWorker()
{
    for (int channel = 1; channel <= radioCount; channel++)
        for (const bool edge : {false, true})
            for (const bool pinHigh : {false, true})
            {
                configure(RF_MODE_G3RUH, RF_SX1278, true, true);
                init();
                auto &radio = radios[channel - 1];
                radio.rx = fixtureG3ruh(secondPacket);
                fire(channel, true);
                assert(APRS_rest(RadioRest::Hold) == RestAnswer::Receiving);
                const int before = rxCallbacks;
                while (radio.fifoOffset < radio.rx.size())
                {
                    runWorker(channel);
                    fire(channel, true);
                }
                assert(APRS_rest(RadioRest::Hold) == RestAnswer::Receiving);
                poll("complete");
                assert(rxCallbacks == before + 1);

                assert(APRS_rest(RadioRest::Hold) == RestAnswer::Resting);
                radio.rx = fixtureG3ruh(secondPacket);
                radio.fifoOffset = 0;
                if (edge)
                    fire(channel, true); // The ISR still runs until the CPU stops.
                runWorker(channel);
                assert(radio.fifoOffset == 0);
                pinLevel = pinHigh ? [](int) { return 1; } : [](int) { return 0; };
                APRS_resume();
                pinLevel = nullptr;
                runWorker(channel);
                assert((radio.fifoOffset > 0) == (edge || pinHigh));
            }
}

// A light sleep hides the edge of the interrupt. The pin still tells of the frame.
static void restFindsMissedFrame()
{
    for (int channel = 1; channel <= radioCount; channel++)
        for (const bool arrived : {false, true})
        {
            configureLora(false);
            init();
            auto &radio = radios[channel - 1];
            assert(APRS_rest(RadioRest::Hold) == RestAnswer::Resting);
            radio.rx = prefixPacket(secondPacket);
            tick(fw::radio::rxListenWindowMs); // Without a frame the radio is due for a setup.
            const int before = rxCallbacks;
            const unsigned begins = radio.begins;
            resumeWith(arrived && channel == 1, arrived && channel == 2);
            poll("the frame comes before the setup");
            assert(rxCallbacks == before + arrived && radio.begins == begins + !arrived);
        }
}

// A radio that failed does not keep the device awake, unless its setup is near.
static void restWhileFailed()
{
    failuresExpected = true;
    for (const RadioRest level : {RadioRest::Hold, RadioRest::Asleep})
        for (int channel = 1; channel <= radioCount; channel++)
        {
            auto &radio = radios[channel - 1];
            configureLora(false);
            init();
            failForLong(channel);
            const Outcome kept{channel};
            sendQueuedAt(channel, clockMs);
            tick(28999);
            poll("waits for the setup");
            assert(kept.waits());
            const bool hold = level == RadioRest::Hold;
            assert(APRS_rest(level) == RestAnswer::Resting);
            assert(hold ? kept.waits() : kept.ended(false));
            tick(1000);
            radio.beginResult = 0;
            resumeWith(false);
            const unsigned begins = radio.begins;
            poll("set up at once");
            assert(radio.begins == begins + 1 && sentOn(channel) == hold);
            if (hold)
                finishIfRf2(channel);
            assert(!hold || kept.ended(true));
            radio.tx.clear();
            poll("only once");
            assert(!sentOn(channel));

            failForLong(channel);
            const Outcome soon{channel};
            sendQueuedAt(channel, clockMs);
            tick(29000);
            assert(APRS_rest(level) == RestAnswer::OnAir && soon.waits());
            tick(1000);
            radio.beginResult = 0;
            poll("sends");
            assert(sentOn(channel));
            finishIfRf2(channel);

            // Still dead after the rest: the chip is asked, not searched for 10 s.
            failForLong(channel);
            assert(APRS_rest(level) == RestAnswer::Resting);
            radio.absent = true;
            resumeWith(false);
            const unsigned tried = radio.begins;
            poll("still dead");
            assert(radio.begins == tried && isState(channel, fw::radio::LinkState::Failed));
            tick(29990); // The setup of the other radio took some ms, too.
            poll("before the next retry");
            assert(radio.begins == tried);
            radio.absent = false;
            radio.beginResult = 0;
            tick(10);
            poll("back");
            assert(isState(channel, fw::radio::LinkState::Listening));
        }
}

// taskAPRS may have looked at the rest just before it began, and hand its frame over at
// any moment of the question. That frame is not lost: it goes out after the rest.
static int lateChannel = 0;
static unsigned lateAfter = 0;
static void frameEntersRest()
{
    unsigned rested = 0;
    for (const RadioRest level : {RadioRest::Hold, RadioRest::Asleep})
        for (int channel = 1; channel <= radioCount; channel++)
            for (unsigned look = 0; look < 12; look++)
            {
                configureLora(false);
                init();
                lateChannel = channel;
                lateAfter = look;
                onMillis = [] {
                    if (lateAfter-- == 0)
                    {
                        onMillis = nullptr;
                        sendFresh(lateChannel, shortPacket);
                    }
                };
                const RestAnswer answer = APRS_rest(level);
                const bool entered = !onMillis;
                onMillis = nullptr;
                assert(!entered || txBusy(channel));
                rested += entered && answer == RestAnswer::Resting;
                resumeWith(false);
                poll("after the rest");
                assert(sentOn(channel) == entered);
                if (entered)
                    finishIfRf2(channel);
                radios[channel - 1].tx.clear();
            }
    assert(rested > 0);
#ifdef RF2
    // A producer that holds the slot of RF2 may be about to fill it.
    configureLora(false);
    init();
    sendFresh(2, shortPacket);
    poll("sends");
    finishRf2();
    heldElsewhere = [] { return true; };
    assert(APRS_rest(RadioRest::Hold) == RestAnswer::Busy && !APRS_radioResting());
    heldElsewhere = nullptr;
    assert(APRS_rest(RadioRest::Hold) == RestAnswer::Resting);
    resumeWith(false);
#endif
}

// The frame of a radio that failed is given up for a sleep, and counted on either radio.
static void restReportsDrop()
{
    failuresExpected = true;
    for (int channel = 1; channel <= radioCount; channel++)
    {
        configureLora(false);
        init();
        failForLong(channel);
        const Outcome waiting{channel};
        sendQueuedAt(channel, clockMs);
        const auto dropped = status.dropCount.load();
        assert(APRS_rest(RadioRest::Hold) == RestAnswer::Resting && waiting.waits() && status.dropCount == dropped);
        assert(APRS_rest(RadioRest::Asleep) == RestAnswer::Resting);
        assert(waiting.ended(false) && status.dropCount == dropped + 1);
        radios[channel - 1].beginResult = 0;
        resumeWith(false);
        poll("goes on");
        assert(!sentOn(channel) && status.dropCount == dropped + 1);
    }
}

static void capture(int channel)
{
    radioPorts[channel - 1]->capture(fw::radio::chipSettings(config, channel));
}

// Decides whether Mode A may take the supply. Another task at the radio changes nothing.
static void inUse()
{
    for (int channel = 1; channel <= radioCount; channel++)
    {
        configureLora(false);
        for (int other = 1; other <= radioCount; other++)
            storedOf(other).en = other == channel;
        init();
        assert(APRS_radioInUse());
        storedOf(channel).en = false;
        capture(channel);
        assert(APRS_radioInUse()); // It still runs.
        initChannel(channel);
        assert(!APRS_radioInUse());
        taskId = 7;
        assert(xSemaphoreTakeRecursive(radioMutex, 0));
        taskId = 0;
        assert(!APRS_radioInUse());
        taskId = 7;
        xSemaphoreGiveRecursive(radioMutex);
        taskId = 0;
        assert(!APRS_radioInUse() && APRS_rest(RadioRest::Asleep) == RestAnswer::Resting && !APRS_radioInUse());
        storedOf(channel).en = true;
        initChannel(channel);
        assert(APRS_radioInUse() && APRS_radioResting()); // Waits for its supply.
        APRS_resume();
        poll("set up");
        assert(APRS_radioInUse());
    }
}

// A claim ends the rest that it began, and no other.
static void restClaims()
{
    using fw::radio::RestClaim;
    configureLora(false);
    init();
    {
        RestClaim parked;
        assert(parked.ask(RadioRest::Asleep));
        parked.commit();
    }
    assert(APRS_radioResting());
    {
        RestClaim button; // The supply is off already, and the button is let go.
        assert(button.ask(RadioRest::Asleep) && button.ask(RadioRest::Hold) && button.mayCut());
    }
    assert(APRS_radioResting());
    APRS_resume();
    {
        RestClaim first;
        assert(first.ask(RadioRest::Hold));
        {
            RestClaim second;
            assert(second.ask(RadioRest::Hold) && second.ask(RadioRest::Asleep));
        }
        assert(APRS_radioResting());
    }
    assert(!APRS_radioResting());
    poll("goes on");
    // More is refused: the first right stays, and its end lets the radios go on.
    {
        RestClaim raised;
        assert(raised.ask(RadioRest::Hold) && !raised.mayCut());
        taskId = 7;
        assert(xSemaphoreTakeRecursive(radioMutex, 0));
        taskId = 0;
        assert(!raised.ask(RadioRest::Asleep) && raised && !raised.mayCut() && APRS_radioResting());
        taskId = 7;
        xSemaphoreGiveRecursive(radioMutex);
        taskId = 0;
    }
    assert(!APRS_radioResting());
    {
        RestClaim refused;
        sendFresh(1, shortPacket);
        assert(!refused.ask(RadioRest::Asleep) && !refused);
    }
    poll("sends");
    worksOn(1, false);
}

// A frame that is queued in a short rest goes out after it.
static void sendAfterRest()
{
    for (const RadioRest level : {RadioRest::Hold, RadioRest::Asleep})
        for (int channel = 1; channel <= radioCount; channel++)
        {
            configureLora(false);
            init();
            assert(APRS_rest(level) == RestAnswer::Resting);
            sendFresh(channel, shortPacket);
            poll("in the rest");
            assert(!sentOn(channel));
            resumeWith(false);
            poll("after the rest");
            assert(sentOn(channel));
            finishIfRf2(channel);
            worksOn(channel, false);
        }
}

#ifdef RF2
// A producer takes the queue lock after the poll saw the frame and before it
// can remove it. RX was already paused for the transmit and must run again.
static void rf2MissedDequeue()
{
    for (const bool cad : {false, true})
    {
        configureLora(cad);
        init();
        sendFresh(2, shortPacket);
        static unsigned takes;
        takes = 0;
        heldElsewhere = [] { return ++takes > 1; };
        poll("queue held by a producer");
        heldElsewhere = nullptr;
        assert(!sentOn(2) && APRS_rf2TxBusy());
        const int before = rxCallbacks;
        inject(2, prefixPacket(secondPacket), false);
        poll("RF2 still receives");
        assert(rxCallbacks == before + 1);
        poll("RF2 sends");
        assert(sentOn(2));
        finishRf2();
    }
}

// A pass does one thing per radio: a frame that arrives while the pass ends a
// transmit is delivered by the next pass, 10 ms later.
static void rf2ReceiveAfterTx()
{
    configureLora(false);
    init();
    send(2, shortPacket);
    poll("start");
    fire(2, false);
    radios[1].rx = prefixPacket(secondPacket);
    radios[1].onReceive = [] {
        radios[1].onReceive = nullptr;
        fire(2, false);
    };
    poll("RF2 done, frame arrives");
    assert(!APRS_rf2TxBusy() && rxCallbacks == 0);
    poll("frame delivered");
    assert(rxCallbacks == 1);
}

// Another task holds the mutex of the waiting frame for a moment just when the frame
// must go. It may not be sent later for that.
static void rf2DropWhileHeld()
{
    failuresExpected = true;
    configureLora(false);
    init();
    failRadio(2);
    const Outcome changed{2};
    sendQueuedAt(2, clockMs);
    poll("waits");
    assert(changed.waits());
    radios[1].beginResult = 0;
    config.rf1.ax25 = !config.rf1.ax25;
    heldElsewhere = [] { return true; };
    assert(initChannel(2));
    heldElsewhere = nullptr;
    poll("another format");
    assert(!sentOn(2) && changed.ended(false));

    // The end is not reported, but the chip works.
    const Outcome late{2};
    sendQueuedAt(2, clockMs);
    poll("starts");
    assert(sentOn(2));
    radios[1].tx.clear();
    tick(10000);
    // The frame is back in its place before the receiver starts.
    radios[1].onReceive = [] { heldElsewhere = [] { return true; }; };
    poll("times out");
    heldElsewhere = nullptr;
    radios[1].onReceive = nullptr;
    failurePass("not again");
    assert(!sentOn(2) && late.ended(false));
}

// TX done of one frame must not end the next one.
static void rf2StaleTxDone()
{
    configureLora(false);
    init();
    send(2, shortPacket);
    poll("start");
    finishRf2();
    send(2, secondPacket);
    poll("start the next frame");
    poll("still on air");
    assert(APRS_rf2TxBusy());
    // The interrupt of a frame that ended just before the transmit.
    radios[1].lateFrame = true;
    fire(2, false);
    poll("not cut");
    poll("still not");
    assert(APRS_rf2TxBusy());
    radios[1].lateFrame = false;
    finishRf2();
}
#endif

static const std::map<std::string, void (*)()> cases{
    {"ais-read-error", aisReadError},
    {"cad-off-ends-wait", cadOffEndsWait},
    {"current-limits", currentLimits},
    {"fsk-stale-tail", fskStaleTail},
    {"hold-ends-before-age-limit", holdEndsBeforeAgeLimit},
    {"init-drops-refill", initDropsRefillRequest},
    {"refill-after-transmit", refillAfterTransmit},
    {"setup-waits-for-reception", setupWaitsForReception},
    {"refill-during-hold", refillDuringHold},
    {"settings-while-fifo-busy", settingsWhileFifoBusy},
    {"sx126x-fsk-length", sx126xFskLength},
    {"unknown-mode-rearms", unknownModeRearms},
    {"lora-stale-tail", loraStaleTail},
    {"ais-stale-tail", aisStaleTail},
    {"receive-deadline", receiveDeadline},
    {"queued-frame-at-deadline", queuedFrameAtDeadline},
    {"ready-frame-at-deadline", readyFrameAtDeadline},
    {"holds-for-reception", holdsForReception},
    {"frame-before-claim", frameBeforeClaim},
    {"claim-while-fifo-busy", claimWhileFifoBusy},
    {"failed-init-retries", failedInitRetries},
    {"silent-chip-retry", silentChipRetry},
    {"corrected-type", correctedType},
    {"failed-radio-keeps-frame", failedRadioKeepsFrame},
    {"lost-in-transmit", lostInTransmit},
    {"header-error-storm", headerErrorStorm},
    {"retry-during-change", retryDuringChange},
    {"encodes-for-the-chip", encodesForTheChip},
    {"failed-rearm", failedRearm},
    {"failed-restore", failedRestore},
    {"refused-setting", refusedSetting},
    {"refused-power", refusedPower},
    {"refused-setter", refusedSetter},
    {"refused-frame-setter", refusedFrameSetter},
    {"fifo-worker-missing", fifoWorkerMissing},
    {"one-error-is-repeated", oneErrorIsRepeated},
    {"doubtful-rearm", doubtfulRearm},
    {"doubtful-restore", doubtfulRestore},
    {"failure-logs", failureLogs},
    {"enable-creates-radio", enableCreatesRadio},
    {"disable-during-cad-wait", disableDuringCadWait},
    {"disable-sleeps", disableSleeps},
    {"disable-ends-retries", disableEndsRetries},
    {"silent-scan", silentScan},
    {"quiet-chip-is-checked", quietChipIsChecked},
    {"shown-status", shownStatus},
    {"cad-is-lora-only", cadIsLoraOnly},
    {"tx-state-during-callback", txStateDuringCallback},
    {"send-after-rest", sendAfterRest},
    {"rest-keeps-quiet", restKeepsQuiet},
    {"wake-pins", wakePins},
#if CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND
    {"rest-keeps-pins", restKeepsPins},
#endif
    {"rest-takes-settings", restTakesSettings},
    {"rest-refused", restRefused},
    {"rest-with-fifo-worker", restWithFifoWorker},
    {"rest-finds-missed-frame", restFindsMissedFrame},
    {"rest-while-failed", restWhileFailed},
    {"frame-enters-rest", frameEntersRest},
    {"rest-reports-drop", restReportsDrop},
    {"rest-claims", restClaims},
    {"in-use", inUse},
    {"rest-loses-chip", restLosesChip},
    {"listens-during-cad-wait", listensDuringCadWait},
    {"rx-load", rxLoadCounted},
    {"rx-load-unknown", rxLoadUnknown},
#ifdef RF2
    {"rf2-missed-dequeue", rf2MissedDequeue},
    {"rf2-receive-after-tx", rf2ReceiveAfterTx},
    {"rf2-disable-on-air", rf2DisableOnAir},
    {"rf2-drop-while-held", rf2DropWhileHeld},
    {"rf2-stale-tx-done", rf2StaleTxDone},
#endif
};

int main(int argc, char **argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2)
    {
        for (const auto &entry : cases)
            puts(entry.first.c_str());
        return 0;
    }
    cases.at(argv[1])();
    return 0;
}
