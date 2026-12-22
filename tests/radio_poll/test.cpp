// Runs single poll cases against the fake HAL of tests/radio_oracle and
// asserts on the result, where the oracle only compares whole traces.
#define main oracle_main
#include "oracle.cpp"
#undef main
#include <map>

void fifoAdd(); // ISR of the RF1 transmit FIFO

#ifdef RF2
static constexpr int radioCount = 2;
#else
static constexpr int radioCount = 1;
#endif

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
                config.rf_cad = on;
#ifdef RF2
            else
                config.rf1_cad = on;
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

static const std::map<std::string, void (*)()> cases{
    {"ais-read-error", aisReadError},
    {"cad-off-ends-wait", cadOffEndsWait},
    {"current-limits", currentLimits},
    {"fsk-stale-tail", fskStaleTail},
    {"init-drops-refill", initDropsRefillRequest},
    {"refill-after-transmit", refillAfterTransmit},
    {"refill-during-hold", refillDuringHold},
    {"settings-while-fifo-busy", settingsWhileFifoBusy},
    {"sx126x-fsk-length", sx126xFskLength},
    {"unknown-mode-rearms", unknownModeRearms},
    {"lora-stale-tail", loraStaleTail},
    {"ais-stale-tail", aisStaleTail},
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
