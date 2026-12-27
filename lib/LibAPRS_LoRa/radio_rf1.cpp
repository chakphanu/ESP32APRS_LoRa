#include "radio_internal.h"
#include "../../include/board/profile.h"

// The first radio: its state, interrupts, FIFO worker, blocking transmit and
// poll step. Other files reach it through rf1Port.

// Poll-side copy of the radio settings; see radio_settings.h.
static fw::radio::RadioSettings rf1Settings;
std::atomic<fw::radio::FrameFormat> rf1Format{fw::radio::FrameFormat{}};
TaskHandle_t fifoTaskHandle;
static IRadioHal *radioHal = nullptr;
static RadioRx rxState;
static fw::radio::RadioMachine rf1Link;

static uint8_t rxBuff[MAX_RFBUFF];
static int rxBuffLen = 0;
static float fifoRssi;
static uint8_t *txBufPtr;
static size_t txBuf_len;
static int remLength;
static std::atomic<uint32_t> flagAddFifo{0};
uint32_t rf1QueuedMs = 0;
static bool rf1Repeats = false; // The queued frame has failed once.

static void captureRf1Settings(const fw::radio::RadioSettings &settings);
static bool pollRf1();
static RestAnswer rf1MayRest(bool &frameWaits);

// Ends the queued frame and frees the transmit slot.
static void endRf1Frame(bool sent)
{
    rf1Repeats = false;
    aprs_tx_callback(sent);
    ax25_stateTx = false;
}

// The FIFO was rewound for a possible retry. A settings change may
// already have dropped it and a producer may have filled the slot again.
static void clearRf1Frame(bool sent)
{
    while (tx_getchar() != -1)
        ;
    if (!sent)
        radioNoteTxQueued(false);
    endRf1Frame(sent);
}

static void dropRf1Frame()
{
    if (ax25_stateTx)
        clearRf1Frame(false);
}

static void finishRf1Retry()
{
    if (rf1Repeats)
        clearRf1Frame(true);
}

static void captureRf1Settings(const fw::radio::RadioSettings &settings)
{
    rf1Settings = settings;
    const fw::radio::FrameFormat format(rf1Settings);
    // A frame that waits for this radio was encoded for the settings before.
    if (ax25_stateTx && !format.encodesLike(rf1Format))
        dropRf1Frame();
    rf1Format = format;
}

IRAM_ATTR void fifoAdd(void)
{
    flagAddFifo.store(1, std::memory_order_release);
}

IRAM_ATTR void fifoGet(void)
{
    rxState.onFifo();
}

IRAM_ATTR void setFlag()
{
    rxState.onDone();
}

static void disableInterrupt()
{
    if (fifoTaskHandle)
    {
        RadioLock guard(fifoMutex);
        rxState.disable();
    }
    else
        rxState.disable();
}

void startRx()
{
    rxBuffLen = 0;
    // LoRa and AIS read into a separate packet buffer.
    if (rf1Settings.mode == RF_MODE_G3RUH || rf1Settings.mode == RF_MODE_GFSK)
        memset(rxBuff, 0, sizeof(rxBuff));

    if (rf1Settings.mode == RF_MODE_G3RUH)
    {
        // uint8_t syncWord[] = {0x45,0x13,0xf2,0xb7}; //VX8-DR Delay 100mS,Last byte[0xec,0xef,0xb9,0x8d,0x45,0x13,0xf2,0xb7,0xd3,0x27,0xda,0xef,0x42]
        // uint8_t syncWord[] = {0x3f,0xed}; //FTM350 Delay 100mS,Last byte[0xf5,0xd4,0xd9,0x59,0x7,0xc2,0x1,0x3f,0xed,0x9f,0xd1,0xcc,0xa,0xd8,0x56,0x17,0xb4,0x8e]
        // uint8_t syncWord[] = {0x4, 0x1, 0x43};
        uint8_t syncWord[] = {0xd9};
        radioHal->setSyncWord(syncWord, sizeof(syncWord));
        // if (config.rf.type == RF_SX1272 || config.rf.type == RF_SX1273 || config.rf.type == RF_SX1276 || config.rf.type == RF_SX1278 || config.rf.type == RF_SX1279)
        //{

        // rxTimeout = millis() + 10000;
        //      radioHal->setFifoFullAction(fifoGet);
        //      radioHal->fixedPacketLengthMode(0);
        //  }else if (config.rf.type == RF_SX1261 || config.rf.type == RF_SX1262 || config.rf.type == RF_SX1268 || config.rf.type == RF_SX126x)
        //  {
        //      radioHal->fixedPacketLengthMode(RADIOLIB_SX126X_MAX_PACKET_LENGTH);
        //}
    }
    // else if (rf1Settings.mode == RF_MODE_AIS)
    //{
    //  uint8_t syncWord[] = {0xcc, 0xcc, 0xcc};
    //  radioHal->setSyncWord(syncWord, 3);
    //      radioHal->setCRC(0);
    //      //radioHal->fixedPacketLengthMode(RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK); // payload[168bit:21Byte]+CRC[2Byte]+Flag7E[1Byte]
    //      if (config.rf.type == RF_SX1261 || config.rf.type == RF_SX1262 || config.rf.type == RF_SX1268 || config.rf.type == RF_SX126x)
    //          radioHal->fixedPacketLengthMode(RADIOLIB_SX126X_MAX_PACKET_LENGTH);
    //      else
    //          radioHal->fixedPacketLengthMode(RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK);
    //}

    rxState.arm();
    // put module back to listen mode
    if (!chipUsable(rf1Port, confirmed([] { return radioHal->startReceive(); })))
    {
        disableInterrupt();
        return;
    }
    rf1Link.arm(millis(), fw::radio::listenWindowMs(rf1Settings.mode == RF_MODE_G3RUH));
    // we're ready to receive more packets,
    // enable interrupt service routine
    // radioHal->setDio0Action(setFlag);
}

static rfRxInfoType radioRecvStatus()
{
    return readSignal(radioHal, 1, rf1Settings.type, rf1Settings.mode,
                      rf1Settings.lnaExtDb, rf1Settings.rxBoost, rf1Settings.bandwidthKhz);
}

// False when there is nothing to do.
static bool serviceRxFifo()
{
    if (!rxState.pending())
        return false;
    RadioLock guard(fifoMutex);
    if (APRS_radioResting() || !rxState.takeFifo() || !radioHal)
        return false;
    if (rxBuffLen == 0)
        fifoRssi = radioRecvStatus().rssi;
    if (radioHal->fifoGet(rxBuff, MAX_RFBUFF, &rxBuffLen))
        rxState.finishFifo();
    return true;
}

// Do not hold fifoMutex across transmit(): the FIFO worker must run then.
static void publishTxFifo(uint8_t *data, int length)
{
    RadioLock guard(fifoMutex);
    flagAddFifo.store(0, std::memory_order_relaxed);
    txBufPtr = data;
    txBuf_len = length;
    remLength = length;
}

void taskADDFifo(void *pvParameters)
{
    for (;;)
    {
        if (flagAddFifo.load(std::memory_order_relaxed))
        {
            RadioLock guard(fifoMutex);
            if (flagAddFifo.exchange(0, std::memory_order_acquire) &&
                txBufPtr && remLength > 0 && radioHal)
                radioHal->fifoAdd(txBufPtr, txBuf_len, &remLength);
        }
        else if (!serviceRxFifo())
            vTaskDelay(1);
    }
}

// RF1 also drops a pending SX127x refill request with its interrupts.
static void stopRf1()
{
    disableInterrupt();
    flagAddFifo = false;
    rf1Link.close(millis());
}

constexpr RadioPort rf1Port{
    1, radioSlot, radioHal, rxState, rf1Link, rf1Settings, rxBuff, rxBuffLen, fifoRssi,
    fifoTaskHandle, taskADDFifo, "taskADDFifo", setFlag, fifoGet, nullptr,
    stopRf1, startRx, radioRecvStatus, fw::board::profile.radio[0].currentLimit,
    rf1Format, captureRf1Settings, pollRf1, rf1MayRest, dropRf1Frame, finishRf1Retry, nullptr};

// Copies the queued RF1 frame from the software FIFO into the workspace,
// after the G3RUH sync flags when needed. Bytes beyond the workspace stay
// queued, as before.
static size_t loadTxFrame(uint8_t mode)
{
    uint8_t *frame = pollWork.frame;
    size_t length = 0;
    if (mode == RF_MODE_G3RUH)
        while (length < fw::radio::g3ruhPrefix)
            frame[length++] = 0x7E;
    while (length < sizeof(pollWork.frame))
    {
        const int c = tx_getchar();
        if (c == -1)
            break;
        frame[length++] = (uint8_t)c;
    }
    return length;
}

// Lends a long SX127x frame to the FIFO worker for the duration of one
// blocking transmit and takes it back before the workspace is reused.
class TxFifoLoan
{
public:
    TxFifoLoan(uint8_t *frame, size_t length)
    {
        if (RadioSlot::isSX127x(rf1Settings.type) && fifoTaskHandle && length > RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK)
        {
            publishTxFifo(frame, length);
            radioHal->setFifoFullAction(fifoAdd);
            delay(fw::radio::txFifoPrimeMs);
        }
    }
    ~TxFifoLoan()
    {
        if (fifoTaskHandle)
            publishTxFifo(nullptr, 0);
    }
    TxFifoLoan(const TxFifoLoan &) = delete;
    TxFifoLoan &operator=(const TxFifoLoan &) = delete;
};

// Sets one part of the modulation of a frame.
template <typename Call>
static int16_t setForTx(Call call)
{
    const int16_t code = confirmed(call);
    if (code != RADIOLIB_ERR_NONE)
        rf1Link.note(code);
    return code;
}

// The transmits return RADIOLIB_ERR_NONE when the frame went out, or why not. They
// leave in ended why the receiver cannot be started again, or 0.
static int16_t transmitFrame(size_t length, int16_t &ended)
{
    bool sent = false;
    const int16_t code = radioHal->transmit(pollWork.frame, length, txLimitMs(rf1Settings, length), sent);
    if (code == RADIOLIB_ERR_NONE)
        return code;
    ended = radioHal->finishTransmit(&sent);
    return sent ? RADIOLIB_ERR_NONE : code;
}

// Sends a fixed-length FSK frame and keeps the channel for the frame tail.
static int16_t transmitFixed(size_t length, uint8_t *syncWord, uint8_t syncLength, int16_t &ended)
{
    TxFifoLoan loan(pollWork.frame, length);
    int16_t code = setForTx([&] { return radioHal->setSyncWord(syncWord, syncLength); });
    if (code != RADIOLIB_ERR_NONE)
        return code;
    code = transmitFrame(length, ended);
    delay(fw::radio::txHoldMs);
    return code;
}

// Returns the RF1 FSK receiver to its variable or FIFO length setup.
static int16_t restoreFskRx()
{
    int16_t state = RADIOLIB_ERR_NONE;
    if (RadioSlot::isSX127x(rf1Settings.type))
    {
        if (rf1Settings.dio1 > -1)
        { // Use DIO1 for fifo interrupt
            radioHal->setFifoFullAction(fifoGet);
            state = radioHal->fixedPacketLengthMode(0);
        }
        else
        {
            state = radioHal->fixedPacketLengthMode(RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK);
            radioHal->setDio0Action(setFlag);
        }
    }
    else if (RadioSlot::isSX126x(rf1Settings.type))
    {
        state = radioHal->fixedPacketLengthMode(RADIOLIB_SX126X_MAX_PACKET_LENGTH);
        radioHal->setDio0Action(setFlag);
    }
    return state;
}

static int16_t transmitG3ruh(size_t length, int16_t &ended)
{
    fw::radio::encodeG3ruh(pollWork.frame, length); // Send LSB first
    int16_t code = setForTx([] { return radioHal->setCRC(0); });
    if (code == RADIOLIB_ERR_NONE)
        code = setForTx([&] { return radioHal->fixedPacketLengthMode(length); });
    // The 0x7E flags after NRZI, scrambling and bit reversal.
    G3ruhTxSync sync;
    if (code == RADIOLIB_ERR_NONE)
        code = transmitFixed(length, sync.bytes, sizeof(sync.bytes), ended);
    if (ended != RADIOLIB_ERR_NONE)
        return code;
    uint8_t receiveSync[] = {0xd9};
    radioHal->setSyncWord(receiveSync, 1);
    ended = confirmed(restoreFskRx);
    return code;
}

static int16_t transmitGfsk(size_t length, int16_t &ended)
{
    fw::radio::encodeGfsk(pollWork.frame, length); // Send LSB first
    int16_t code = setForTx([&] { return radioHal->fixedPacketLengthMode(length); });
    if (code == RADIOLIB_ERR_NONE)
        code = setForTx([] { return radioHal->setCRC(1); });
    uint8_t syncWordTX[] = {0x84, 0xB5, 0x12, 0xAD};
    if (code == RADIOLIB_ERR_NONE)
        code = transmitFixed(length, syncWordTX, 4, ended);
    if (ended == RADIOLIB_ERR_NONE)
        ended = confirmed(restoreFskRx);
    return code;
}

// Sends the queued RF1 frame unless LoRa CAD keeps it waiting. The transmit
// blocks, so it ends within this pass. Returns true when one was attempted.
static bool transmitRf1(const fw::radio::LinkFacts &facts)
{
    // A frame being received, an RX event or a busy FIFO worker keep the frame queued.
    if ((fw::radio::txMayWaitForRx(millis(), facts.txQueuedMs) && frameArriving(rf1Port)) || !claimReceiver(rf1Port))
        return false;
    if (!rf1Link.pause(millis()) || (facts.useCad && !cadChannelReady(radioHal, rf1Link.cadGate())))
    {
        // Keep the frame queued and stay in RX until the channel clears
        startRx();
        return false;
    }
    LED_Status(200, 0, 0);
    const size_t length = loadTxFrame(rf1Settings.mode);
    rf1Link.startTx(millis());
    int16_t ended = RADIOLIB_ERR_NONE;
    int16_t code = RADIOLIB_ERR_UNKNOWN;
    if (rf1Settings.mode == RF_MODE_G3RUH)
        code = transmitG3ruh(length, ended);
    else if (rf1Settings.mode == RF_MODE_GFSK)
        code = transmitGfsk(length, ended);
    else if (length > 0)
        code = transmitFrame(length, ended);
    rf1Link.endTx(millis());
    LED_Status(0, 0, 0);
    // Once more after the next setup, but only when the chip was lost. Any other error
    // would come again, and after a timeout alone the frame may have gone out.
    const bool mayRepeat = !rf1Repeats && (code == RADIOLIB_ERR_TX_TIMEOUT || chipLost(code));
    if (!mayRepeat)
        endRf1Frame(code == RADIOLIB_ERR_NONE);
    if (chipUsable(rf1Port, ended))
        startRx();
    if (!mayRepeat)
        return true;
    if (rf1Link.state() == fw::radio::LinkState::Failed)
    {
        rf1Repeats = true;
        tx_rewind();
    }
    else
        endRf1Frame(false);
    return true;
}

static fw::radio::LinkFacts rf1Facts()
{
    // The producer owns the timestamp until it publishes the complete frame.
    const bool queued = ax25_stateTx.load(std::memory_order_acquire);
    return {rf1Settings.enabled, radioHal != nullptr, rxState.ready(), queued, false,
            rf1Settings.cad && rf1Settings.mode == RF_MODE_LoRa, queued ? rf1QueuedMs : 0};
}

static RestAnswer rf1MayRest(bool &frameWaits)
{
    const fw::radio::LinkFacts facts = rf1Facts();
    frameWaits = facts.txQueued;
    return mayRest(rf1Port, facts);
}

static bool pollRf1()
{
    using fw::radio::Step;
    fw::radio::LinkFacts facts = rf1Facts();
    Step step = rf1Link.next(facts, millis());
    // Also before a frame: a chip that lost its settings must not transmit.
    if ((step == Step::Check || step == Step::Transmit) && !receiverRuns(rf1Port))
        step = rf1Link.next(facts, millis());
    // transmitRf1 reports the end of its own transmit. A machine still on air
    // here missed it, so set the radio up again.
    if (step == Step::Init && setupWaits(rf1Port))
        return false;
    if (step == Step::Init || step == Step::FinishTx)
    {
        setUp(rf1Port);
        facts = rf1Facts();
        step = rf1Link.next(facts, millis());
    }
    switch (step)
    {
    case Step::Receive:
        return receive(rf1Port);
    case Step::Transmit:
        return transmitRf1(facts);
    case Step::DropFrame:
        dropRf1Frame();
        return false;
    default:
        return false;
    }
}
