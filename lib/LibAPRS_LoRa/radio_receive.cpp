#include "radio_internal.h"
#include "modem_bits.h"
#include "ais.h"
#include "rx_load.h"

// Reads and decodes the frames of either radio.

// One set of RX buffers serves both radios because APRS_poll handles them in
// turn under radioMutex. Decode results borrow it only until the frame is
// delivered. The AIS buffers do not fit on the poll task stack.
fw::radio::PollWorkspace pollWork;
static AisWorkspace aisWork;

// The web reads these counters. They have a lock of their own, as radioMutex is
// held for a whole frame.
static StaticSemaphore_t loadLockStorage;
static const SemaphoreHandle_t loadMutex = xSemaphoreCreateRecursiveMutexStatic(&loadLockStorage);
static fw::radio::RxLoad loads[radioCount];

static void countLoad(uint8_t channel, uint32_t airtimeMs, bool crcError)
{
    RadioLock guard(loadMutex);
    loads[channel - 1].add(millis(), airtimeMs, crcError);
}

fw::radio::RxLoadReading APRS_rxLoad(uint8_t channel)
{
    if (channel < 1 || channel > radioCount)
        return {0, true, 0};
    RadioLock guard(loadMutex);
    return loads[channel - 1].read(millis()); // Time under the lock: never before the last frame.
}

// The chip reports the length and the data in separate transfers and returns
// the shorter packet when a new one lands in between. Clear the workspace so
// the rest never comes from an earlier frame.
static int16_t readPacket(IRadioHal &hal, int length)
{
    memset(pollWork.frame, 0, sizeof(pollWork.frame));
    return hal.readData(pollWork.frame, length);
}

static void deliverAx25(const uint8_t *frame, size_t length)
{
    ax25_reset_context(&AX25, aprs_rf_callback);
    AX25.frame_len = length;
    memcpy(AX25.buf, frame, length);
    ax25_decode(&AX25);
}

int deliverTnc2(const char *text, size_t length)
{
    // Local TNC2 reception needs the AX.25 body and FCS, not a stuffed TX packet.
    ax25frame frame;
    if (!ax25_encode(frame, text, length))
        return 0;
    ax25_reset_context(&AX25, aprs_rf_callback);
    if (!ax25_build_frame(AX25, frame))
        return 0;
    ax25_decode(&AX25);
    return AX25.frame_len;
}

// Fixed-length FSK frames come from the chip or from the FIFO worker buffer.
// They are bit-reversed into the workspace so the receiver can be rearmed
// before decoding.
static size_t readFskFrame(const RadioPort &port)
{
    int numBytes;
    if (!RadioSlot::usesFifo(port.settings.type, port.settings.mode, port.settings.dio1))
    {
        pollRx = port.status();
        const size_t length = port.hal->getPacketLength();
        const int16_t state = length && length <= MAX_RFBUFF
                                  ? port.hal->readData(port.fifoBuff, length)
                                  : RADIOLIB_ERR_PACKET_TOO_LONG;
        // A fixed-size chip packet can extend beyond the HDLC frame. Only
        // those decoders verify their own FCS. Plain text needs a good CRC.
        const bool hdlc = port.settings.mode == RF_MODE_G3RUH || port.settings.ax25;
        numBytes = state == RADIOLIB_ERR_NONE || (hdlc && state == RADIOLIB_ERR_CRC_MISMATCH)
                       ? static_cast<int>(length) : 0;
    }
    else
    {
        pollRx = {port.channel, port.fifoRssi, 0, 0};
        numBytes = port.fifoLen;
    }
    if (numBytes > MAX_RFBUFF)
        numBytes = MAX_RFBUFF;
    flipBit(port.fifoBuff, pollWork.frame, numBytes);
    LED_Status(0, 200, 0);
    port.rearm();
    return numBytes;
}

static void deliverPayload(const fw::radio::Payload &payload)
{
    if (payload.kind == fw::radio::PayloadKind::Ax25)
        deliverAx25(payload.bytes, payload.size);
    else if (payload.kind == fw::radio::PayloadKind::Tnc2)
        deliverTnc2(reinterpret_cast<const char *>(payload.bytes), payload.size);
}

static void receiveAis(const RadioPort &port)
{
    int numBytes = port.hal->getPacketLength();
    if (numBytes > MAX_RFBUFF)
        numBytes = MAX_RFBUFF;
    if (numBytes <= 0)
        return;
    pollRx = port.status();
    if (readPacket(*port.hal, numBytes) != RADIOLIB_ERR_NONE)
        return;
    LED_Status(0, 200, 0);
    fw::radio::prepareAis(pollWork.frame, numBytes);
    size_t offset = 0;
    size_t remaining = numBytes;
    do
    {
        const fw::radio::AisFrame ais = fw::radio::nextAis(pollWork.frame + offset, remaining);
        if (ais.bytes)
        {
            ais_to_nmea(ais.bytes, ais.size, aisWork.nmea, sizeof(aisWork.nmea));
            log_d("AIS NMEA: %s", aisWork.nmea);
            const size_t length = ais2aprs(aisWork);
            if (length > 0)
                deliverTnc2(aisWork.packet, length);
        }
        if (!ais.consumed || ais.consumed > remaining)
            break;
        remaining -= ais.consumed;
        offset += ais.consumed;
    } while (remaining >= 10);
}

// Reads, rearms and decodes one completed frame. Returns true for a LoRa
// frame read without error, as the poll reports activity for those only.
static bool receiveFrame(const RadioPort &port)
{
    bool received = false;
    if (port.settings.mode == RF_MODE_G3RUH)
    {
        const size_t length = readFskFrame(port);
        countLoad(port.channel, 0, false);
        deliverPayload(fw::radio::decodeG3ruh(pollWork, length));
    }
    else if (port.settings.mode == RF_MODE_AIS)
    {
        receiveAis(port);
        countLoad(port.channel, 0, false);
        port.rearm();
    }
    else if (port.settings.mode == RF_MODE_GFSK)
    {
        const size_t length = readFskFrame(port);
        countLoad(port.channel, 0, false);
        deliverPayload(fw::radio::decodeGfsk(pollWork, length, port.settings.ax25));
    }
    else if (port.settings.mode == RF_MODE_LoRa)
    {
        LED_Status(0, 200, 0);
        const int numBytes = port.hal->getPacketLength();
        const uint8_t codingRate = port.hal->rxCodingRate(); // readData clears the flags.
        const int state = readPacket(*port.hal, numBytes);
        pollRx = port.status();
        pollRx.codingRate = codingRate;
        pollRx.airtimeMs = fw::radio::rxAirtimeMs(numBytes, port.settings.sf, port.settings.bandwidthKhz,
                                                  codingRate, port.settings.preamble);
        port.rearm();
        if (state == RADIOLIB_ERR_NONE || state == RADIOLIB_ERR_CRC_MISMATCH)
            countLoad(port.channel, pollRx.airtimeMs, state == RADIOLIB_ERR_CRC_MISMATCH);
        if (state == RADIOLIB_ERR_NONE)
        {
            log_d("[LoRa%u] Received packet! %d Byte", port.channel, numBytes);
            const fw::radio::Payload payload = fw::radio::decodeLora(pollWork, numBytes);
            if (numBytes > 10 && payload.kind == fw::radio::PayloadKind::Empty && pollWork.frame[0] == 0x7E)
                log_d("[LoRa%u] HDLC decode failed! %d Byte", port.channel, numBytes);
            deliverPayload(payload);
            received = true;
        }
        else
        {
            log_d("[LoRa%u] Receive failed, code %d", port.channel, state);
        }
    }
    if (port.link.state() == fw::radio::LinkState::Paused)
        port.rearm(); // An unknown mode left the receiver off.
    return received;
}

// Delivers the frame that RadioRx published for this radio.
bool claimReceiver(const RadioPort &port)
{
    // A receiver that is already off has no frame to lose.
    if (!port.fifoTask)
        return port.rx.disabled() || port.rx.tryPause();
    // takeFifo() returns the state to Listening while the worker uses SPI.
    // Wait for the next poll if the worker is still in that interval.
    RadioLock guard(fifoMutex, 0);
    return guard && (port.rx.disabled() || port.rx.tryPause());
}

bool frameArriving(const RadioPort &port)
{
    if (port.settings.mode != RF_MODE_LoRa)
        return false;
    RadioLock guard(fifoMutex, 0);
    if (!guard)
        return true; // The FIFO worker has the bus: ask again in the next pass.
    if (!port.rx.listening())
        return false;
    const fw::radio::Reception seen = port.hal->reception();
    if (seen == fw::radio::Reception::None)
    {
        port.link.rxHold().reset();
        return false;
    }
    bool forget = false;
    const bool wait = port.link.rxHold().holds(seen, millis(), forget);
    if (forget)
        port.hal->clearReception();
    return wait;
}

bool setupWaits(const RadioPort &port)
{
    // Only the end of the listen window: the other setups are wanted at once.
    if (!port.settings.enabled || !port.link.listenWindowOver(millis()))
        return false;
    // A frame may have ended since the poll looked for one.
    return frameArriving(port) || port.rx.ready();
}

bool receiverRuns(const RadioPort &port)
{
    // Leave a frame and the bus of a busy FIFO worker alone.
    RadioLock guard(fifoMutex, 0);
    if (!guard || !port.rx.listening())
        return true;
    int16_t code = port.hal->checkReceiver();
    if (code != RADIOLIB_ERR_NONE)
        code = port.hal->checkReceiver();
    if (code == RADIOLIB_ERR_NONE)
    {
        port.link.checked(millis());
        return true;
    }
    // A frame that ended while the chip was asked stops its receiver.
    if (!port.rx.listening())
        return true;
    port.rx.disable();
    port.link.fail(millis(), code);
    return false;
}

bool receive(const RadioPort &port)
{
    port.rx.takeReady();
    port.link.pause(millis());
    const bool received = receiveFrame(port);
    LED_Status(0, 0, 0);
    return received;
}

// The HAL samples FSK RSSI once per frame. SNR and frequency error are
// LoRa measurements and must never be inherited from another reception.
rfRxInfoType readSignal(IRadioHal *hal, uint8_t channel, uint8_t type,
                        uint8_t mode, float gainDb, bool boost, float bandwidth)
{
    const bool sx126x = type == RF_SX1261 || type == RF_SX1262 ||
                        type == RF_SX1268 || type == RF_SX126x;
    if (boost && sx126x)
        gainDb += RF_RX_BOOST_GAIN_DB;
    if (mode != RF_MODE_LoRa)
        return {channel, hal->getRSSI(false, true) - gainDb, 0, 0};

    float level = hal->getRSSI(true, false);
    const float quality = hal->getSNR();
    const float error = hal->getFrequencyError();
    if (sx126x && (int)level == -127)
    {
        const float floor = -174 + 10 * log10(bandwidth * 1000.0) + 6;
        level = floor + quality;
    }
    level -= gainDb;
    log_d("[LoRa RF%u] RSSI:%.1f dBm SNR:%.1f dB FreqErr:%.1f Hz", channel, level, quality, error);
    return {channel, level, quality, error, 0, 0, true};
}
