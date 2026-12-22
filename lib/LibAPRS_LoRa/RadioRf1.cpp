#include "RadioInternal.hpp"

// The first radio: its state, interrupts, FIFO worker, blocking transmit and
// poll step. Other files reach it through rf1Port.

// Poll-side copy of the radio settings; see RadioSettings.hpp.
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

void captureRf1Settings(const Configuration &c)
{
    rf1Settings = settingsOf(c.rf, c.rf);
    rf1Format = fw::radio::FrameFormat(rf1Settings);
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

void radioSleep()
{
    RadioLock lock(radioMutex);
    RadioLock fifoGuard(fifoMutex);
    rxState.disable();
    if (radioHal)
        radioHal->sleep();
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

static void serviceRxFifo()
{
    RadioLock guard(fifoMutex);
    if (!rxState.takeFifo() || !radioHal)
        return;
    if (rxBuffLen == 0)
        fifoRssi = radioRecvStatus().rssi;
    if (radioHal->fifoGet(rxBuff, MAX_RFBUFF, &rxBuffLen))
        rxState.finishFifo();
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
        else if (rxState.pending())
            serviceRxFifo();
        else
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

#if defined(T_BEAM_S3_1W)
// The 1 W PA module drives the SX1262 at full power; use the chip
// maximum overcurrent threshold like the vendor example does.
static constexpr float rf1CurrentLimit = 140;
#else
static constexpr float rf1CurrentLimit = 120;
#endif

constexpr RadioPort rf1Port{
    1, radioSlot, radioHal, rxState, rf1Link, rf1Settings, rxBuff, rxBuffLen, fifoRssi,
    fifoTaskHandle, taskADDFifo, "taskADDFifo", setFlag, fifoGet, nullptr,
    stopRf1, startRx, radioRecvStatus, rf1CurrentLimit};

// Copies the queued RF1 frame from the software FIFO into the workspace,
// after the G3RUH sync flags when needed. Bytes beyond the workspace stay
// queued, as before.
static size_t loadTxFrame(uint8_t mode)
{
    uint8_t *frame = pollWork.frame;
    size_t length = 0;
    if (mode == RF_MODE_G3RUH)
        while (length < G3RUH_TX_FLAGS)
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
static bool setForTx(Call call)
{
    const int16_t code = confirmed(call);
    if (code != RADIOLIB_ERR_NONE)
        rf1Link.note(code);
    return code == RADIOLIB_ERR_NONE;
}

// Sends the workspace. ended: an error when the PA may still be on.
static bool transmitFrame(size_t length, int16_t &ended)
{
    const fw::radio::RadioSettings &s = rf1Settings;
    const uint32_t limitMs = s.mode == RF_MODE_LoRa ? fw::radio::loraTxLimitMs(length, s.sf, s.bandwidthKhz, s.preamble)
                                                    : fw::radio::fskTxLimitMs(length, s.br, s.preamble);
    if (radioHal->transmit(pollWork.frame, length, limitMs) == RADIOLIB_ERR_NONE)
        return true;
    ended = radioHal->finishTransmit();
    return false;
}

// Sends a fixed-length FSK frame and keeps the channel for the frame tail.
static bool transmitFixed(size_t length, uint8_t *syncWord, uint8_t syncLength, int16_t &ended)
{
    TxFifoLoan loan(pollWork.frame, length);
    if (!setForTx([&] { return radioHal->setSyncWord(syncWord, syncLength); }))
        return false;
    const bool sent = transmitFrame(length, ended);
    delay(fw::radio::txHoldMs);
    return sent;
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

// Both leave in ended why the receiver cannot be started again, or 0.
static bool transmitG3ruh(size_t length, int16_t &ended)
{
    fw::radio::encodeG3ruh(pollWork.frame, length); // Send LSB first
    const bool ready = setForTx([] { return radioHal->setCRC(0); }) &&
                       setForTx([&] { return radioHal->fixedPacketLengthMode(length); });
    // The 0x7E flags after NRZI, scrambling and bit reversal.
    uint8_t syncWordTX[] = {0xf5, 0xd4, 0xd9, 0x59, 0x7, 0xc2, 0x1, 0x3f};
    const bool sent = ready && transmitFixed(length, syncWordTX, 8, ended);
    if (ended != RADIOLIB_ERR_NONE)
        return sent;
    syncWordTX[0] = 0xd9;
    radioHal->setSyncWord(syncWordTX, 1);
    ended = confirmed(restoreFskRx);
    return sent;
}

static bool transmitGfsk(size_t length, int16_t &ended)
{
    fw::radio::encodeGfsk(pollWork.frame, length); // Send LSB first
    const bool ready = setForTx([&] { return radioHal->fixedPacketLengthMode(length); }) &&
                       setForTx([] { return radioHal->setCRC(1); });
    uint8_t syncWordTX[] = {0x84, 0xB5, 0x12, 0xAD};
    const bool sent = ready && transmitFixed(length, syncWordTX, 4, ended);
    if (ended == RADIOLIB_ERR_NONE)
        ended = confirmed(restoreFskRx);
    return sent;
}

// Sends the queued RF1 frame unless LoRa CAD keeps it waiting. The transmit
// blocks, so it ends within this pass. Returns true when one was attempted.
static bool transmitRf1(bool useCad)
{
    // An RX event or a busy FIFO worker keeps the frame queued.
    if (!claimReceiver(rf1Port))
        return false;
    if (!rf1Link.pause(millis()) || (useCad && !cadChannelReady(radioHal, rf1Link.cadGate())))
    {
        // Keep the frame queued and stay in RX until the channel clears
        startRx();
        return false;
    }
    LED_Status(200, 0, 0);
    const size_t length = loadTxFrame(rf1Settings.mode);
    rf1Link.startTx(millis());
    int16_t ended = RADIOLIB_ERR_NONE;
    bool txSuccess;
    if (rf1Settings.mode == RF_MODE_G3RUH)
        txSuccess = transmitG3ruh(length, ended);
    else if (rf1Settings.mode == RF_MODE_GFSK)
        txSuccess = transmitGfsk(length, ended);
    else
        txSuccess = length > 0 && transmitFrame(length, ended);
    rf1Link.endTx(millis());
    LED_Status(0, 0, 0);
    aprs_tx_callback(txSuccess);
    ax25_stateTx = false;
    if (chipUsable(rf1Port, ended))
        startRx();
    return true;
}

// Reports the queued frame as not sent and frees the transmit slot.
static void dropRf1Frame()
{
    while (tx_getchar() != -1)
        ;
    aprs_tx_callback(false);
    ax25_stateTx = false;
}

static fw::radio::LinkFacts rf1Facts()
{
    return {rf1Settings.enabled, radioHal != nullptr, rxState.ready(), ax25_stateTx, false,
            rf1Settings.cad && rf1Settings.mode == RF_MODE_LoRa};
}

bool pollRf1()
{
    using fw::radio::Step;
    fw::radio::LinkFacts facts = rf1Facts();
    Step step = rf1Link.next(facts, millis());
    // Also before a frame: a chip that lost its settings must not transmit.
    if ((step == Step::Check || step == Step::Transmit) && !receiverRuns(rf1Port))
        step = rf1Link.next(facts, millis());
    // transmitRf1 reports the end of its own transmit. A machine still on air
    // here missed it, so set the radio up again.
    if (step == Step::Init || step == Step::FinishTx)
    {
        setUpRf1();
        facts = rf1Facts();
        step = rf1Link.next(facts, millis());
    }
    switch (step)
    {
    case Step::Receive:
        return receive(rf1Port);
    case Step::Transmit:
        return transmitRf1(facts.useCad);
    case Step::DropFrame:
        dropRf1Frame();
        return false;
    default:
        return false;
    }
}
