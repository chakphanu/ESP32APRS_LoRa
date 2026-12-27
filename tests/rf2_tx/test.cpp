// RF2 transmits asynchronously: one poll pass starts the frame, a later one
// finishes it after TX done or a timeout.
#define main oracle_main
#include "oracle.cpp"
#undef main
#include "library.cpp"

static FakeRadio &radio = radios[1];

static bool pass()
{
    const bool active = APRS_poll();
    checkLinks();
    return active;
}

// Queues `length` bytes as they are; the encoder is not part of this test.
static void queueFrame(size_t length)
{
    Bytes frame(length, 0x55);
    radio.tx.clear();
    assert(tx2Enqueue(frame.data(), frame.size(), clockMs));
}

static bool frameQueued(size_t length)
{
    return tx2Pending && tx2PendingLen == length && radio.tx.empty();
}

static void setup(int mode, int type, int8_t dio1)
{
    configure(mode, type, true, true);
    config.rf1.dio1_gpio = dio1;
    init();
}

// Stop the producer before each handoff. No timestamp is published yet.
static void queuedTimestamps()
{
    assert(!ax25_stateTx && !rf2TxActive && !tx2Pending);
    rf1QueuedMs = 123;
    const auto filling = rf1Facts();
    assert(!filling.txQueued && filling.txQueuedMs == 0);
    ax25_stateTx = true;
    const auto ready = rf1Facts();
    assert(ready.txQueued && ready.txQueuedMs == 123);
    ax25_stateTx = false;

    taskId = 7;
    assert(xSemaphoreTake(tx2Mutex, 0) == pdTRUE);
    tx2QueuedMs = 456;
    taskId = 0;
    const auto busy = tx2Snapshot();
    assert(busy.slot == Tx2Slot::InUse && busy.queuedMs == 0 && APRS_rf2TxBusy());
    bool waits = false;
    assert(rf2MayRest(waits) == RestAnswer::Busy);
    taskId = 7;
    xSemaphoreGive(tx2Mutex);
    taskId = 0;
    const auto empty = tx2Snapshot();
    assert(empty.slot == Tx2Slot::Empty && empty.queuedMs == 0);
    queueFrame(17);
    const auto pending = rf2Facts(tx2Snapshot());
    assert(pending.txQueued && pending.txQueuedMs == clockMs);
    assert(clearRf2Frame());
    assert(tx2Snapshot().queuedMs == 0);
}

// The FIFO worker owns the receiver between two chunks of a frame.
static void claimDuringReceive()
{
    setup(RF_MODE_GFSK, RF_SX1278, 22);
    assert(radio.fixedLength == 0 && radio.fifo && radio.dio && radio.fifo != radio.dio);
    // DIO0 also rises for a received packet, which only the worker may take.
    radio.dio();
    assert(!rxState1.takeReady());
    radio.fifo();
    assert(rxState1.takeFifo());
    queueFrame(21);
    radio.fifo();
    assert(!pass() && frameQueued(21) && rxState1.takeFifo());
    radio.rx = transform(ax25Packet(secondPacket), false, false);
    while (radio.fifoOffset < radio.rx.size())
    {
        radio.fifo();
        serviceRxFifo1();
    }
    pass();
    assert(rxCallbacks == 1 && frameQueued(21));

    taskId = 2;
    {
        RadioLock worker(fifoMutex);
        taskId = 0;
        assert(!pass() && frameQueued(21));
        taskId = 2;
    }
    taskId = 0;
    assert(pass() && rf2TxActive && !tx2Pending);
    radio.dio();
    assert(pass() && !rf2TxActive);
}

// startTransmit() on an SX127x does not set the length in fixed mode, so the
// poll sets it for each frame and restores the FIFO setup afterwards.
static void packetLengths()
{
    for (const int mode : {RF_MODE_GFSK, RF_MODE_G3RUH})
    {
        setup(mode, RF_SX1278, 22);
        for (const size_t length : {17, 64})
        {
            queueFrame(length);
            assert(pass() && rf2TxActive && radio.tx.size() == length && radio.fixedLength == (int)length);
            assert(!pass() && rf2TxActive);
            radio.dio();
            assert(pass() && !rf2TxActive && radio.fixedLength == 0 && !rxState1.disabled());
        }
        queueFrame(65);
        assert(!pass() && !rf2TxActive && radio.tx.empty() && !rxState1.disabled());
    }
    // Without DIO1 the receiver returns to the fixed maximum.
    setup(RF_MODE_GFSK, RF_SX1278, -1);
    queueFrame(25);
    assert(pass() && radio.fixedLength == 25);
    radio.dio();
    assert(pass() && radio.fixedLength == 64);
}

static void failures()
{
    setup(RF_MODE_GFSK, RF_SX1278, 22);
    queueFrame(33);
    assert(pass());
    tick(txLimitMs(rf2Settings, 33) - 1);
    assert(!pass() && rf2TxActive);
    tick(1);
    assert(!pass() && !rf2TxActive && radio.fixedLength == 0 && !rxState1.disabled());
    // An SX127x sends each bit twice in Manchester, and the slowest frame takes long.
    config.rf1.encoding = RADIOLIB_ENCODING_MANCHESTER;
    config.rf1.br = 0.6f;
    assert(setUpRadio(2));
    assert( txLimitMs(rf2Settings, 64) > 2 * 8 * 64 / 0.6f);
    queueFrame(60);
    assert(pass());
    tick(2 * 8 * 60 / 0.6f);
    assert(!pass() && rf2TxActive);
    radio.dio();
    assert(pass() && !rf2TxActive);
    radio.txResult = -1;
    queueFrame(32);
    assert(!pass() && !rf2TxActive && radio.fixedLength == 0 && !rxState1.disabled());
    radio.txResult = 0;
    // Setting the length fails: nothing is sent and the receiver is set up again.
    failuresExpected = true;
    radio.fixedResult = -1;
    queueFrame(31);
    assert(!pass() && !rf2TxActive && radio.tx.empty() && !rxState1.disabled());
    radio.fixedResult = 0;
    failuresExpected = false;
    errorLogs = 0;
}

static void channelActivity()
{
    clockMs = UINT32_MAX - 100;
    setup(RF_MODE_LoRa, RF_SX1262, 22);
    config.rf1.cad = true;
    radio.fixedLength = -1;
    // A received frame comes before the scan.
    queueFrame(90);
    inject(2, prefixPacket(secondPacket), false);
    const int received = rxCallbacks;
    pass();
    assert(rxCallbacks == received + 1 && frameQueued(90) && radio.scans == 0);
    // The backoff is 200 ms with the fake random(). RX stays armed meanwhile.
    radio.cadResult = RADIOLIB_LORA_DETECTED;
    assert(!pass() && frameQueued(90) && radio.scans == 1 && !rxState1.disabled());
    tick(199);
    const unsigned rearms = radio.receives;
    assert(!pass() && frameQueued(90) && radio.scans == 1 && radio.receives == rearms);
    tick(1);
    radio.cadResult = RADIOLIB_CHANNEL_FREE;
    assert(pass() && radio.tx.size() == 90 && radio.scans == 2 && radio.fixedLength == -1);
    // RF2 disabled on air: the pass that finishes the frame also shuts it down.
    config.rf1.en = false;
    radio.dio();
    assert(pass() && !rf2TxActive && rxState1.disabled() && !radioHal1);
}

// A machine that lost track of the radio refuses to pause. The poll must not
// transmit then; it listens again, which repairs the state, and keeps the frame.
static void lostState()
{
    setup(RF_MODE_LoRa, RF_SX1262, 22);
    // Closed without a setup, as by new settings in a rest: the poll makes it up first.
    rf2Link.close(clockMs);
    queueFrame(30);
    assert(APRS_poll() && rf2TxActive && radio.tx.size() == 30 && errorLogs == 0);
    radio.dio();
    assert(APRS_poll() && !rf2TxActive && !rxState1.disabled());

    rf2Link.pause(clockMs);
    queueFrame(30);
    assert(!APRS_poll() && frameQueued(30) && !rf2TxActive && !rxState1.disabled());
    // The first refusal is logged, later ones wait for a minute to pass.
    assert(errorLogs == 1);
    assert(APRS_poll() && rf2TxActive && radio.tx.size() == 30);
    radio.dio();
    assert(APRS_poll() && !rf2TxActive && !rxState1.disabled());

    rf2Link.pause(clockMs);
    const int received = rxCallbacks;
    inject(2, prefixPacket(secondPacket), false);
    APRS_poll();
    assert(rxCallbacks == received + 1 && !rxState1.disabled());
    assert(rf2Link.state() == fw::radio::LinkState::Listening);

    tick(fw::radio::reportIntervalMs);
    APRS_poll();
    assert(errorLogs == 2 && rf2Link.refusals().count == 0);

    // On air without a frame: the next pass or a setup from outside repairs it.
    for (const bool setup : {false, true})
    {
        rf2TxDone = false;
        assert(rf2Link.pause(clockMs) && rf2Link.startTx(clockMs));
        queueFrame(30);
        if (setup)
            assert(setUpRadio(2));
        else
            assert(!APRS_poll());
        assert(frameQueued(30));
        assert(rf2Link.state() == fw::radio::LinkState::Listening && !rxState1.disabled());
        assert(APRS_poll() && rf2TxActive && radio.tx.size() == 30);
        // A real transmit still refuses the setup.
        assert(!setUpRadio(2) && rf2Link.state() == fw::radio::LinkState::Transmitting);
        radio.dio();
        assert(APRS_poll() && !rf2TxActive && !rxState1.disabled());
    }
}

static void runTests()
{
    queuedTimestamps();
    claimDuringReceive();
    packetLengths();
    failures();
    channelActivity();
    lostState();
    puts("RF2 FIFO, packet sent, length restore, timeout, RX priority and CAD passed");
}

#ifdef ESP_PLATFORM
extern "C" void app_main() { runTests(); puts("TEST_END"); }
#else
int main() { runTests(); }
#endif
