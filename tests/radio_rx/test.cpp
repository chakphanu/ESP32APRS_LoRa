// Interrupt handlers, FIFO service and signal readings of both radios, one
// call at a time. tests/radio_oracle covers them through whole poll passes.
#define main oracle_main
#include "oracle.cpp"
#undef main
#include "library.cpp"

static FakeRadio &first = radios[0], &second = radios[1];

static void checkSignal(const rfRxInfoType &sample, uint8_t channel, float rssi, float snr = 0, float error = 0)
{
    assert(sample.rfch == channel && std::fabs(sample.rssi - rssi) < 0.001f);
    assert(sample.snr == snr && sample.freqErr == error);
}

static void setSignal(FakeRadio &radio, float rssi, float snr = 0, float error = 0)
{
    radio.rssi = rssi;
    radio.snr = snr;
    radio.freqError = error;
}

static void packetEvents()
{
    // Edges before the setup are ignored.
    setFlag();
    fifoGet1();
    assert(rxState.disabled() && rxState1.disabled());

    configure(RF_MODE_LoRa, RF_SX1262, false, false);
    config.rf1.type = RF_SX1276;
    config.rf.lna_ext = 8;
    config.rf1.lna_ext = 3;
    config.rf1.bw = 250;
    config.rf1.rx_boost = true;
    init();
    setSignal(first, -89.5f, 4.5f, -810);
    setSignal(second, -67, -3.5f, 222);

    // An edge inside startReceive() counts, and only once.
    first.onReceive = setFlag;
    startRx();
    first.onReceive = nullptr;
    assert(rxState.takeReady() && !rxState.takeReady());
    startRx();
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
    first.rssi = second.rssi = -127;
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
}

static void fifoEvents()
{
    configure(RF_MODE_GFSK, RF_SX1276, true, true);
    config.rf1.type = RF_SX1278;
    config.rf1.mode = RF_MODE_G3RUH;
    config.rf.lna_ext = 8;
    config.rf1.lna_ext = 3;
    init();
    // No SNR or frequency error on frames that are not LoRa.
    setSignal(first, -97, 4.5f, -810);
    setSignal(second, -80, -3.5f, 222);
    checkSignal(radioRecvStatus(), 1, -105);
    checkSignal(radioRecvStatus1(), 2, -83);

    first.rx = {1, 2};
    second.rx = {3, 4};
    first.fifoChunk = second.fifoChunk = 1;
    fifoGet();
    fifoGet1();
    first.onFifoRead = fifoGet;
    serviceRxFifo();
    assert(rxState.pending() && rxState1.pending());
    assert(rxBuffLen == 1 && rx1BuffLen == 0 && !rxState.takeReady());
    // A later chunk must keep the signal from the first transfer.
    serviceRxFifo1();
    first.rssi = second.rssi = -45;
    fifoGet1();
    serviceRxFifo1();
    assert(rxState1.takeReady() && !rxState1.takeReady());
    assert(rx1BuffLen == 2 && fifoRssi1 == -83 && rxState.pending());
    serviceRxFifo();
    assert(!rxState.pending() && rxState.takeReady() && !rxState.takeReady());
    assert(rxBuffLen == 2 && rxBuff[0] == 1 && rxBuff[1] == 2 && fifoRssi == -105);

    // Rearm clears the old length. Disable cancels a queued edge before SPI.
    startRx();
    startRx1();
    assert(rxBuffLen == 0 && rx1BuffLen == 0 && !rxBuff[0] && !rx1Buff[0]);
    first.rx = {4};
    fifoGet();
    fifoGet1();
    disableInterrupt1();
    serviceRxFifo1();
    assert(second.fifoOffset == 0 && rx1BuffLen == 0 && rxState1.disabled());
    serviceRxFifo();
    assert(rxState.takeReady() && fifoRssi == -53 && rxBuffLen == 1);
    disableInterrupt();
    assert(rxState.disabled());
}

static void modeChanges()
{
    // The noise floor fallback is for LoRa only.
    setSignal(first, -127, 7.25f, 174);
    for (const auto mode : {RF_MODE_GFSK, RF_MODE_G3RUH, RF_MODE_AIS})
        checkSignal(readSignal(radioHal, 1, RF_SX1262, mode, 8, true, 125), 1, -137);
    rf1Settings.mode = RF_MODE_LoRa;
    first.rssi = -76;
    startRx();
    setFlag();
    assert(rxState.takeReady());
    checkSignal(radioRecvStatus(), 1, -84, 7.25f, 174);
}

// The RF1 case of lostState() in tests/rf2_tx.
static void lostState()
{
    configure(RF_MODE_LoRa, RF_SX1262, false, true);
    init();
    // The tests above rearm by hand, which the machines refuse. Report that now.
    APRS_poll();
    tick(fw::radio::reportIntervalMs);
    errorLogs = 0;
    // Closed without a setup, as by new settings in a rest: the poll makes it up first.
    rf1Link.close(clockMs);
    first.tx.clear();
    send(1, secondPacket);
    assert(APRS_poll() && !first.tx.empty() && !ax25_stateTx && errorLogs == 0);

    rf1Link.pause(clockMs);
    first.tx.clear();
    send(1, secondPacket);
    assert(!APRS_poll() && first.tx.empty() && ax25_stateTx && !rxState.disabled());
    // The first refusal is logged, later ones wait for a minute to pass.
    assert(errorLogs == 1);
    assert(APRS_poll() && !first.tx.empty() && !ax25_stateTx);

    rf1Link.pause(clockMs);
    const int received = rxCallbacks;
    inject(1, prefixPacket(secondPacket), false);
    APRS_poll();
    assert(rxCallbacks == received + 1 && !rxState.disabled());
    assert(rf1Link.state() == fw::radio::LinkState::Listening);

    tick(fw::radio::reportIntervalMs);
    APRS_poll();
    assert(errorLogs == 2 && rf1Link.refusals().count == 0);

    // Still on air, although a transmit ends within its pass: the poll or a setup from
    // outside repairs it.
    for (const bool setup : {false, true})
    {
        assert(rf1Link.pause(clockMs) && rf1Link.startTx(clockMs));
        first.tx.clear();
        send(1, secondPacket);
        if (setup)
            setUpRadio(1);
        assert(APRS_poll() && !first.tx.empty() && !ax25_stateTx);
        const int received = rxCallbacks;
        inject(1, prefixPacket(secondPacket), false);
        APRS_poll();
        assert(rxCallbacks == received + 1 && !rxState.disabled());
        assert(rf1Link.state() == fw::radio::LinkState::Listening);
    }
}

// What the poll keeps with a frame: the coding rate of its header and the time
// that it was on air.
static void airtime()
{
    // The tests above rearm by hand, which the machines refuse. Report that now.
    const auto setUpFresh = [](int mode) {
        configure(mode, RF_SX1276, false, false);
        init();
        APRS_poll();
        tick(fw::radio::reportIntervalMs);
        errorLogs = 0;
    };
    setUpFresh(RF_MODE_LoRa);
    // 60 bytes on air at SF12, 125 kHz, 4/8 and a preamble of 8.
    const Bytes frame = prefixPacket("N0CALL>APRS:>" + std::string(44, 'x'));
    assert(frame.size() == 60);
    const auto deliver = [&](int rate, int result = 0) {
        radios[0].codingRate = rate;
        pollRx = {};
        inject(1, frame, false, result);
        poll("airtime");
    };
    deliver(8);
    assert(pollRx.rfch == 1 && pollRx.codingRate == 8 && pollRx.airtimeMs == 3809);
    // A frame with a CRC error was on the air as well.
    deliver(8, RADIOLIB_ERR_CRC_MISMATCH);
    assert(pollRx.codingRate == 8 && pollRx.airtimeMs == 3809);
    // Unknown, never guessed.
    setSignal(first, -90, 0, 0);
    deliver(0);
    assert(pollRx.rfch == 1 && !pollRx.codingRate && !pollRx.airtimeMs);
    assert(pollRx.lora && !pollRx.snr && !pollRx.freqErr);
    setUpFresh(RF_MODE_GFSK);
    radios[0].codingRate = 8;
    // Reuse the LoRa snapshot to catch stale validity after a mode change.
    inject(1, Bytes(40, 0x55), false);
    poll("airtime without LoRa");
    assert(!pollRx.lora);
    assert(pollRx.rfch == 1 && !pollRx.codingRate && !pollRx.airtimeMs);
}

static void runTests()
{
    packetEvents();
    fifoEvents();
    modeChanges();
    airtime();
    lostState();
    puts("Radio RX passed: dual IRQ, FIFO overlap, rearm, RF metadata, gain and mode changes");
}

#ifdef ESP_PLATFORM
extern "C" void app_main() { runTests(); puts("TEST_END"); }
#else
int main() { runTests(); }
#endif
