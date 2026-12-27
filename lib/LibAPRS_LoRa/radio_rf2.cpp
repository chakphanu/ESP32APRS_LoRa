#include "radio_internal.h"

// The second radio: its state, interrupts, FIFO worker, frame queue,
// asynchronous transmit and poll step. Other files reach it through rf2Port.

static void captureRf2Settings(const fw::radio::RadioSettings &settings);
static bool pollRf2();
static RestAnswer rf2MayRest(bool &frameWaits);

// Built into the image only with the second radio, see product/catalog.toml.
static RadioSlot radioSlot1;
// Poll-side copy of the radio settings; see radio_settings.h.
static fw::radio::RadioSettings rf2Settings;
TaskHandle_t fifoTaskHandle1;
static IRadioHal *radioHal1 = nullptr;
static RadioRx rxState1;
static uint8_t rx1Buff[MAX_RFBUFF];
static int rx1BuffLen = 0;
static float fifoRssi1;
static fw::radio::RadioMachine rf2Link;

// Pending frame for the second radio. It is transmitted from APRS_poll() so
// that all radioHal1 and SPI accesses stay in the poll task.
static StaticSemaphore_t tx2Lock;
static const SemaphoreHandle_t tx2Mutex = xSemaphoreCreateMutexStatic(&tx2Lock);
static uint8_t *tx2Pending = NULL;
static size_t tx2PendingLen = 0;
static uint32_t tx2QueuedMs = 0;

// Non-blocking RF2 transmit state; the TX is started and finished from
// APRS_poll() so the poll task is never stuck waiting for the radio.
std::atomic<bool> rf2TxActive{false};
static std::atomic<uint32_t> rf2TxDone{0};

bool tx2Enqueue(uint8_t *data, size_t len, uint32_t queuedMs)
{
    if (tx2Mutex == NULL)
        return false;

    bool queued = false;
    if (xSemaphoreTake(tx2Mutex, pdMS_TO_TICKS(100)) == pdTRUE)
    {
        if (tx2Pending == NULL)
        {
            tx2Pending = (uint8_t *)malloc(len);
            if (tx2Pending != NULL)
            {
                memcpy(tx2Pending, data, len);
                tx2PendingLen = len;
                tx2QueuedMs = queuedMs;
                queued = true;
            }
        }
        xSemaphoreGive(tx2Mutex);
    }
    return queued;
}

static uint8_t *tx2Dequeue(size_t *len, bool startTx, TickType_t wait = 0)
{
    uint8_t *data = NULL;
    *len = 0;
    if (tx2Mutex == NULL)
        return NULL;
    if (xSemaphoreTake(tx2Mutex, wait) == pdTRUE)
    {
        data = tx2Pending;
        // Publish the handoff before making the pending slot look empty.
        if (startTx && data)
            rf2TxActive = true;
        *len = tx2PendingLen;
        tx2Pending = NULL;
        tx2PendingLen = 0;
        xSemaphoreGive(tx2Mutex);
    }
    return data;
}

// Takes back a frame that was not sent, with its age. False when it has no place.
static bool tx2PutBack(uint8_t *data, size_t len)
{
    if (xSemaphoreTake(tx2Mutex, pdMS_TO_TICKS(100)) != pdTRUE)
        return false;
    const bool empty = tx2Pending == NULL;
    if (empty)
    {
        tx2Pending = data;
        tx2PendingLen = len;
    }
    xSemaphoreGive(tx2Mutex);
    return empty;
}

enum class Tx2Slot : uint8_t { Empty, Full, InUse }; // InUse: another task may be filling it.

struct Tx2Snapshot
{
    Tx2Slot slot;
    uint32_t queuedMs;
};

// Only the poll removes a frame. An empty or busy slot lends no timestamp.
static Tx2Snapshot tx2Snapshot()
{
    if (!tx2Mutex)
        return {Tx2Slot::Empty, 0};
    if (xSemaphoreTake(tx2Mutex, 0) != pdTRUE)
        return {Tx2Slot::InUse, 0};
    const Tx2Snapshot snapshot = tx2Pending ? Tx2Snapshot{Tx2Slot::Full, tx2QueuedMs}
                                           : Tx2Snapshot{Tx2Slot::Empty, 0};
    xSemaphoreGive(tx2Mutex);
    return snapshot;
}

// True while a frame is queued or on air on the second radio.
bool APRS_rf2TxBusy(void)
{
    if (!tx2Mutex)
        return false;
    // A producer or consumer holding the mutex is not idle.
    if (xSemaphoreTake(tx2Mutex, 0) != pdTRUE)
        return true;
    const bool busy = rf2TxActive || tx2Pending != nullptr;
    xSemaphoreGive(tx2Mutex);
    return busy;
}

std::atomic<fw::radio::FrameFormat> rf2Format{fw::radio::FrameFormat{}};

// The frame on air, kept for a repeat.
static uint8_t *rf2Frame = nullptr;
static size_t rf2FrameLen = 0;
static bool rf2Repeats = false; // The queued frame has failed once.

// The frame must be gone afterwards. The others hold the mutex only for a copy. False
// when there was none.
static bool clearRf2Frame()
{
    size_t length = 0;
    uint8_t *frame = tx2Dequeue(&length, false, portMAX_DELAY);
    free(frame);
    rf2Repeats = false;
    return frame != nullptr;
}

static void finishRf2Retry()
{
    if (rf2Repeats)
        clearRf2Frame();
}

static void dropRf2Frame()
{
    if (clearRf2Frame())
        radioNoteTxQueued(false);
}

static void captureRf2Settings(const fw::radio::RadioSettings &settings)
{
    rf2Settings = settings;
    const fw::radio::FrameFormat format(rf2Settings);
    // A frame that waits for this radio was encoded for the settings before.
    if (!format.encodesLike(rf2Format))
        dropRf2Frame();
    rf2Format = format;
}

IRAM_ATTR void fifoGet1(void)
{
    rxState1.onFifo();
}

IRAM_ATTR void setFlag1()
{
    if (rf2TxActive.load(std::memory_order_relaxed))
        rf2TxDone.store(1, std::memory_order_release);
    else
        rxState1.onDone();
}

// DIO0 also rises on PayloadReady. In FIFO mode only the worker owns RX.
IRAM_ATTR void setFifoTxDone1()
{
    if (rf2TxActive.load(std::memory_order_relaxed))
        rf2TxDone.store(1, std::memory_order_release);
}

static void disableInterrupt1()
{
    if (fifoTaskHandle1)
    {
        RadioLock guard(fifoMutex);
        rxState1.disable();
    }
    else
        rxState1.disable();
}

void startRx1()
{
    rx1BuffLen = 0;
    // LoRa and AIS read into a separate packet buffer.
    if (rf2Settings.mode == RF_MODE_G3RUH || rf2Settings.mode == RF_MODE_GFSK)
        memset(rx1Buff, 0, sizeof(rx1Buff));

    if (rf2Settings.mode == RF_MODE_G3RUH)
    {
        uint8_t syncWord[] = {0xd9};
        radioHal1->setSyncWord(syncWord, sizeof(syncWord));
    }

    rxState1.arm();
    // put module back to listen mode
    if (!chipUsable(rf2Port, confirmed([] { return radioHal1->startReceive(); })))
    {
        disableInterrupt1();
        return;
    }
    rf2Link.arm(millis(), fw::radio::listenWindowMs(rf2Settings.mode == RF_MODE_G3RUH));
}

static int16_t startRf2Tx(uint8_t *packet, size_t len)
{
    // SX127x startTransmit does not set the payload length in fixed mode.
    if (RadioSlot::usesFixedFsk(rf2Settings.type, rf2Settings.mode))
    {
        if (len > RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK)
            return RADIOLIB_ERR_PACKET_TOO_LONG;
        const int16_t state = radioHal1->fixedPacketLengthMode(static_cast<uint8_t>(len));
        if (state != RADIOLIB_ERR_NONE)
            return state;
    }
    if (rf2Settings.mode == RF_MODE_G3RUH)
    {
        G3ruhTxSync sync;
        const int16_t state = radioHal1->setSyncWord(sync.bytes, sizeof(sync.bytes));
        if (state != RADIOLIB_ERR_NONE)
            return state;
    }
    return radioHal1->startTransmit(packet, len);
}

static void resumeRf2Rx()
{
    if (RadioSlot::usesFixedFsk(rf2Settings.type, rf2Settings.mode))
    {
        const uint8_t length = rf2Settings.dio1 >= 0 ? 0 : RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK;
        if (radioHal1->fixedPacketLengthMode(length) != RADIOLIB_ERR_NONE)
        {
            setUp(rf2Port);
            return;
        }
    }
    startRx1();
}

static rfRxInfoType radioRecvStatus1()
{
    return readSignal(radioHal1, 2, rf2Settings.type, rf2Settings.mode,
                      rf2Settings.lnaExtDb, rf2Settings.rxBoost, rf2Settings.bandwidthKhz);
}

// False when there is nothing to do.
static bool serviceRxFifo1()
{
    if (!rxState1.pending())
        return false;
    RadioLock guard(fifoMutex);
    if (APRS_radioResting() || !rxState1.takeFifo() || !radioHal1)
        return false;
    if (rx1BuffLen == 0)
        fifoRssi1 = radioRecvStatus1().rssi;
    if (radioHal1->fifoGet(rx1Buff, MAX_RFBUFF, &rx1BuffLen))
        rxState1.finishFifo();
    return true;
}

// RF2 has its own nonblocking transmitter and never refills RF1's TX buffer.
void taskADDFifo1(void *pvParameters)
{
    for (;;)
    {
        if (!serviceRxFifo1())
            vTaskDelay(1);
    }
}

static void stopRf2()
{
    disableInterrupt1();
    rf2Link.close(millis());
}

constexpr RadioPort rf2Port{
    2, radioSlot1, radioHal1, rxState1, rf2Link, rf2Settings, rx1Buff, rx1BuffLen, fifoRssi1,
    fifoTaskHandle1, taskADDFifo1, "taskADDFifo1", setFlag1, fifoGet1, setFifoTxDone1,
    stopRf2, startRx1, radioRecvStatus1, 120,
    rf2Format, captureRf2Settings, pollRf2, rf2MayRest, dropRf2Frame, finishRf2Retry, &rf2TxActive};

// Ends a transmit. The receiver starts only when the PA is off.
static bool endRf2Tx(bool sent)
{
    const int16_t ended = radioHal1->finishTransmit(&sent);
    // Keep its place until it is clear whether the chip was lost.
    const bool kept = !sent && !rf2Repeats && rf2Frame && tx2PutBack(rf2Frame, rf2FrameLen);
    // An immediate setup can release the driver below. A pending frame
    // from a different producer must never inherit the old retry marker.
    rf2Repeats = false;
    if (!kept)
        free(rf2Frame);
    rf2Frame = nullptr;
    rf2TxActive = false;
    rf2Link.endTx(millis());
    // An AT command can disable RF2 between startTransmit and TX done.
    if (!rf2Settings.enabled)
        setUp(rf2Port);
    else if (chipUsable(rf2Port, ended))
        resumeRf2Rx();
    // Once more after the next setup, as on RF1.
    rf2Repeats = kept && rf2Link.state() == fw::radio::LinkState::Failed;
    if (kept && !rf2Repeats)
        clearRf2Frame();
    return sent;
}

// Starts the queued RF2 frame; a later pass finishes it, so waiting for the
// radio never blocks the poll task long enough to trip the task watchdog.
static bool startRf2Frame(const fw::radio::LinkFacts &facts)
{
    // A frame being received, an RX event or a busy FIFO worker keep the frame queued.
    if ((fw::radio::txMayWaitForRx(millis(), facts.txQueuedMs) && frameArriving(rf2Port)) || !claimReceiver(rf2Port))
        return false;
    size_t length = 0;
    uint8_t *frame = nullptr;
    if (rf2Link.pause(millis()) && (!facts.useCad || cadChannelReady(radioHal1, rf2Link.cadGate())))
        frame = tx2Dequeue(&length, true);
    if (!frame)
    {
        // The channel is busy or a producer holds the queue: listen again.
        startRx1();
        return false;
    }
    rf2TxDone = false;
    rf2Link.startTx(millis());
    log_d("[RF2] TX %u Byte", (unsigned int)length);
    rf2Frame = frame;
    rf2FrameLen = length;
    const int state = startRf2Tx(frame, length);
    if (state == RADIOLIB_ERR_NONE)
    {
        rf2Link.onAir(millis(), txLimitMs(rf2Settings, length));
        return true;
    }
    log_d("[RF2] TX failed, code %d", state);
    return endRf2Tx(false);
}

static bool finishRf2Frame(bool done)
{
    log_d("[RF2] TX %s in %lums", done ? "done" : "timeout", millis() - rf2Link.snapshot().sinceMs);
    return endRf2Tx(done);
}

// A frame can end between claimReceiver() and the interrupt mask of the transmit.
// Its interrupt must not cut the frame on air. Clear the flag before the pin is
// read: an end that comes in between is seen here or by the next pass.
static bool rf2TxEnded()
{
    return rf2TxActive && rf2TxDone.exchange(0) != 0 && radioHal1->transmitDone();
}

static fw::radio::LinkFacts rf2Facts(Tx2Snapshot tx)
{
    return {rf2Settings.enabled, radioHal1 != nullptr, rxState1.ready(), tx.slot == Tx2Slot::Full, rf2TxEnded(),
            rf2Settings.cad && rf2Settings.mode == RF_MODE_LoRa, tx.queuedMs};
}

static RestAnswer rf2MayRest(bool &frameWaits)
{
    // The facts of a transmit take its end from the ISR, which only the poll may do.
    if (rf2TxActive)
        return RestAnswer::OnAir;
    const Tx2Snapshot tx = tx2Snapshot();
    if (tx.slot == Tx2Slot::InUse)
        return RestAnswer::Busy;
    frameWaits = tx.slot == Tx2Slot::Full;
    return mayRest(rf2Port, rf2Facts(tx));
}

static bool pollRf2()
{
    using fw::radio::Step;
    fw::radio::LinkFacts facts = rf2Facts(tx2Snapshot());
    Step step = rf2Link.next(facts, millis());
    // Also before a frame: a chip that lost its settings must not transmit.
    if ((step == Step::Check || step == Step::Transmit) && !receiverRuns(rf2Port))
        step = rf2Link.next(facts, millis());
    if (step == Step::Init && setupWaits(rf2Port))
        return false;
    if (step == Step::Init)
    {
        setUp(rf2Port);
        facts = rf2Facts(tx2Snapshot());
        step = rf2Link.next(facts, millis());
    }
    switch (step)
    {
    case Step::Receive:
        log_d("RF2 Received");
        return receive(rf2Port);
    case Step::Transmit:
        return startRf2Frame(facts);
    case Step::FinishTx:
        // It may have ended since the facts were read.
        return finishRf2Frame(facts.txDone || rf2TxEnded());
    case Step::DropFrame:
        dropRf2Frame();
        return false;
    default:
        return false;
    }
}
