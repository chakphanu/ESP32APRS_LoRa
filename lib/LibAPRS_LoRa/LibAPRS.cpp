#include "radio_internal.h"
#if CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND
#include <driver/gpio.h>
#endif

// A poll can re-enter APRS_init on timeout. FIFO workers must still be
// able to refill SX127x during a blocking transmit in the poll task.
static StaticSemaphore_t radioLockStorage, fifoLockStorage;
const SemaphoreHandle_t radioMutex = xSemaphoreCreateRecursiveMutexStatic(&radioLockStorage);
const SemaphoreHandle_t fifoMutex = xSemaphoreCreateRecursiveMutexStatic(&fifoLockStorage);

RadioSlot radioSlot;

// Only APRS_poll writes this snapshot. The synchronous AX.25 callback copies
// it before the next packet is processed. FIFO workers never write it.
rfRxInfoType pollRx{};

const rfRxInfoType &APRS_frameRxInfo() { return pollRx; }

// float _freq;

AX25Ctx AX25;

uint8_t chip_type = RF_SX1262;

static uint32_t settingsSeen = UINT32_MAX; // No generation seen yet: the first read copies.

static void captureSettings(const fw::radio::RadioSettings *settings)
{
    for (uint8_t i = 0; i < radioCount; ++i)
        radioPorts[i]->capture(settings[i]);
}

// Radio::Radio()
#if defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C6)
SPIClass spi(FSPI);
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
SPIClass spi(HSPI);
#else
SPIClass spi(VSPI);
#endif

#define countof(a) sizeof(a) / sizeof(a[0])

// AX25Call src;
// AX25Call dst;
// AX25Call path1;
// AX25Call path2;

// char CALL[7] = "NOCALL";
// int CALL_SSID = 0;
// char DST[7] = "APE32L";
// int DST_SSID = 0;
// char PATH1[7] = "WIDE1";
// int PATH1_SSID = 1;
// char PATH2[7] = "WIDE2";
// int PATH2_SSID = 2;

// AX25Call path[8];

// Location packet assembly fields
char latitude[9];
char longtitude[10];
char symbolTable = '/';
char symbol = 'n';

uint8_t power = 10;
uint8_t height = 10;
uint8_t gain = 10;
uint8_t directivity = 10;
/////////////////////////

// Message packet assembly fields
char message_recip[7];
int message_recip_ssid = -1;

int message_seq = 0;
char lastMessage[67];
size_t lastMessageLen;
bool message_autoAck = false;
/////////////////////////

// (2^31 / 180) / 380926 semicircles per Base 91 unit
static unsigned long b91val[4] = {23601572L, 259358L, 2851L, 32L};
// Constants for converting lat/lon to semicircles
static long valtable[] = {1193046471L, 119304647L, 11930465L, 1988411L, 198841L, 19884L, 1988L, 199L, 20L, 2L};

RadioRestoreGuard::RadioRestoreGuard()
{
    if (!radioMutex || xSemaphoreTakeRecursive(radioMutex, 0) != pdTRUE)
        return;

    // RF2 can stay on air after APRS_poll releases radioMutex, even when
    // the live enable setting changes. Only the active handoff matters.
    for (const RadioPort *port : radioPorts)
    {
        if (port->txActive && *port->txActive)
        {
            xSemaphoreGiveRecursive(radioMutex);
            return;
        }
    }

    // Match APRS_init's acquisition order without waiting on a FIFO worker.
    if (!fifoMutex || xSemaphoreTakeRecursive(fifoMutex, 0) != pdTRUE)
    {
        xSemaphoreGiveRecursive(radioMutex);
        return;
    }
    locked_ = true;
}

RadioRestoreGuard::~RadioRestoreGuard()
{
    if (locked_)
    {
        xSemaphoreGiveRecursive(fifoMutex);
        xSemaphoreGiveRecursive(radioMutex);
    }
}

std::atomic<RadioRest> restLevel{RadioRest::None};

bool APRS_radioResting() { return restLevel != RadioRest::None; }

bool APRS_radioInUse()
{
    for (const RadioPort *port : radioPorts)
        if (port->format.load().enabled || APRS_radioStatus(port->channel).state != fw::radio::LinkState::Off)
            return true;
    return false;
}

RestAnswer mayRest(const RadioPort &port, const fw::radio::LinkFacts &facts)
{
    if (port.link.txSoon(facts, millis()))
        return RestAnswer::OnAir;
    return port.rx.ready() || port.rx.pending() ? RestAnswer::Receiving : RestAnswer::Resting;
}

// The ESP-IDF lets every pin of a C3 or C6 float in a light sleep. These keep their level,
// so that the chip is not selected or reset and the antenna switch stays where it is.
static void keepPins([[maybe_unused]] const RadioPort &port)
{
#if CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND
    const fw::radio::RadioSettings &s = port.settings;
    for (const int8_t pin : {s.nss, s.reset, s.rxEn, s.txEn})
        if (pin >= 0)
            gpio_sleep_sel_dis(static_cast<gpio_num_t>(pin));
#endif
}

RestAnswer APRS_rest(RadioRest level, bool *began)
{
    RadioLock lock(radioMutex, 0);
    if (!lock)
        return RestAnswer::Busy;
    RadioLock fifoGuard(fifoMutex, 0);
    if (!fifoGuard)
        return RestAnswer::Busy;
    const RadioRest before = restLevel;
    if (level <= before)
        return RestAnswer::Resting;
    // First, so that taskAPRS keeps its packets from here on. A frame that it was handing
    // over just now is not among those that wait below, and is sent after the rest.
    restLevel = level;
    bool frameWaits[radioCount] = {};
    RestAnswer answer = RestAnswer::Resting;
    for (uint8_t i = 0; i < radioCount && answer == RestAnswer::Resting; ++i)
        answer = radioPorts[i]->mayRest(frameWaits[i]);
    if (answer != RestAnswer::Resting)
    {
        restLevel = before;
        return answer;
    }
    if (began)
        *began = before == RadioRest::None;
    if (level == RadioRest::Asleep)
    {
        for (uint8_t i = 0; i < radioCount; ++i)
            if (frameWaits[i])
                radioPorts[i]->dropFrame();
        for (const RadioPort *port : radioPorts)
            putToSleep(*port);
    }
    for (const RadioPort *port : radioPorts)
        keepPins(*port);
    return answer;
}

uint64_t APRS_wakePins()
{
    RadioLock lock(radioMutex);
    const auto pinOf = [](const RadioPort &port) -> uint64_t {
        // The sync word of G3RUH has one byte only, so noise would raise the pin all the time.
        const bool tells = port.link.state() == fw::radio::LinkState::Listening && port.settings.mode != RF_MODE_G3RUH;
        const int8_t pin = tells ? port.slot.receivePin() : -1;
        return pin >= 0 ? 1ULL << pin : 0;
    };
    uint64_t pins = 0;
    for (const RadioPort *port : radioPorts)
        pins |= pinOf(*port);
    return pins;
}

// The interrupt of a frame that ended in a light sleep is lost, but its pin is high.
static void findMissedFrame(const RadioPort &port)
{
    if (!port.hal || !port.rx.listening())
        return;
    if (!port.fifoTask)
    {
        if (port.hal->transmitDone())
            port.rx.onDone();
    }
    else if (digitalRead(port.settings.dio1))
        port.rx.onFifo();
}

static void goOn(const RadioPort &port)
{
    findMissedFrame(port);
    port.link.retryNow(millis());
}

void APRS_resume()
{
    RadioLock lock(radioMutex);
    RadioLock fifoGuard(fifoMutex);
    if (!APRS_radioResting())
        return;
    for (const RadioPort *port : radioPorts)
        goOn(*port);
    restLevel = RadioRest::None;
}

// Performs a single CAD scan when the gate allows one. Returns false while
// the frame has to wait for a free channel.
bool cadChannelReady(IRadioHal *hal, fw::radio::CadGate &gate)
{
    using fw::radio::CadScan;
    using fw::radio::CadStep;
    const CadStep step = gate.beforeScan(millis());
    if (step == CadStep::Wait)
        return false;
    if (step == CadStep::GiveUp)
    {
        log_d("[CAD] Channel still busy, sending anyway");
        return true;
    }

    const int16_t state = hal->scanChannel(gate.scanLimitMs());
    if (state == RADIOLIB_CHANNEL_FREE)
        return gate.afterScan(CadScan::Free, 0, 0);
    if (state != RADIOLIB_PREAMBLE_DETECTED && state != RADIOLIB_LORA_DETECTED)
        return gate.afterScan(CadScan::Failed, 0, 0); // CAD not supported/failed: do not block the transmission

    log_d("[CAD] Channel busy(%d), TX deferred", state);
    const uint32_t now = millis();
    return gate.afterScan(CadScan::Busy, now, random(fw::radio::cadBackoffMinMs, fw::radio::cadBackoffMaxMs));
}

uint32_t txLimitMs(const fw::radio::RadioSettings &s, size_t length)
{
    using namespace fw::radio;
    if (s.mode == RF_MODE_LoRa)
        return txLimitMs(loraOnAirMs(length, s.sf, s.bandwidthKhz, s.cr, s.preamble));
    const bool manchester = RadioSlot::isSX127x(s.type) && s.encoding == RADIOLIB_ENCODING_MANCHESTER;
    return txLimitMs(fskOnAirMs(length, s.br, fskPreambleBits(s.preamble, RadioSlot::isSX128x(s.type)), manchester));
}

// Encodes the frame with the longest start of the information field that fits, or
// returns 0 if not one byte of it does. The header stays as it is.
static size_t encodeTruncated(uint8_t *out, size_t capacity, const uint8_t *raw, size_t length)
{
    const char *const text = reinterpret_cast<const char *>(raw);
    const void *const colon = memchr(raw, ':', length);
    if (!colon || memchr(raw, 0, length))
        return 0;
    const size_t header = static_cast<const uint8_t *>(colon) - raw + 1;
    // The FCS changes with each cut and the bit stuffing with it, so try byte by byte.
    for (size_t keep = std::min(length - header, capacity); keep > 0; --keep)
    {
        // Not in the middle of a UTF-8 character.
        if (keep < length - header && (raw[header + keep] & 0xC0) == 0x80)
            continue;
        const size_t size = ax25_encode_tnc2(out, capacity, text, header + keep);
        if (size)
        {
            log_w("Frame too long, %u bytes of information cut", unsigned(length - header - keep));
            return size;
        }
    }
    return 0;
}

// Both radios apply the same frame limit before publishing a pending packet.
// Only RF1 can refill an SX127x FIFO during transmit.
static size_t buildRadioPacket(uint8_t *out, const uint8_t *raw, size_t length,
                               fw::radio::FrameFormat format, bool secondary)
{
    if (!length || !raw)
        return 0;
    const bool refill = !secondary && format.fifoRefill && fifoTaskHandle != nullptr;
    const bool shortFifo = RadioSlot::usesFixedFsk(format.type, format.mode) && !refill;
    const size_t limit = shortFifo ? RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK : fw::radio::packetCapacity;
    if (format.ax25)
    {
        const size_t prefix = format.mode == RF_MODE_G3RUH ? fw::radio::g3ruhPrefix : 0;
        // RF1 adds flags and applies the modem transform when draining its FIFO.
        // RF2 queues the final bytes so a retry never transforms them twice.
        const size_t offset = secondary ? prefix : 0;
        size_t size = ax25_encode_tnc2(out + offset, limit - prefix, (const char *)raw, length);
        if (!size && shortFifo && format.truncate)
            size = encodeTruncated(out + offset, limit - prefix, raw, length);
        length = size;
        if (!length || !secondary)
            return length;
        if (prefix)
        {
            memset(out, 0x7e, prefix);
            length += prefix;
            fw::radio::encodeG3ruh(out, length);
        }
        else if (format.mode == RF_MODE_GFSK)
            fw::radio::encodeGfsk(out, length);
        return length;
    }
    // Only LoRa carries plain text: the FSK modes are always AX.25.
    if (format.mode != RF_MODE_LoRa || length > limit - 3)
        return 0;
    out[0] = 0x3C;
    out[1] = 0xff;
    out[2] = 0x01;
    memcpy(out + 3, raw, length);
    return length + 3;
}

void APRS_sendTNC2Pkt(uint8_t *raw, size_t length, uint32_t queuedMs)
{
    rf1QueuedMs = queuedMs; // Before ax25_sendBuf() hands the frame over.
    const fw::radio::FrameFormat format = rf1Format;
    uint8_t packet[MAX_RFBUFF];
    const size_t len = buildRadioPacket(packet, raw, length, format, false);
    if (!len)
    {
        log_w("RF1: cannot encode complete packet (%u bytes)", length);
        radioNoteTxQueued(false);
        return;
    }
    ax25_sendBuf(packet, len);
    radioNoteTxQueued(true);
}

// Queue a TNC2 packet for transmission on the second radio. The frame is built
// here but sent from APRS_poll() so radioHal1 is only touched by the poll task.
void APRS_sendTNC2Pkt2(uint8_t *raw, size_t length, uint32_t queuedMs)
{
    if constexpr (radioCount > 1)
    {
        const fw::radio::FrameFormat format = rf2Format;
        if (!format.enabled)
            return;

        uint8_t packet[MAX_RFBUFF];
        const size_t len = buildRadioPacket(packet, raw, length, format, true);
        if (!len || !tx2Enqueue(packet, len, queuedMs))
        {
            log_w("RF2: cannot encode or queue complete packet (%u bytes)", length);
            radioNoteTxQueued(false);
            return;
        }
        radioNoteTxQueued(true);
    }
}

int APRS_getTNC2Pkt(uint8_t *raw, String info)
{
    return ax25_encode_tnc2(raw, 250, info.c_str(), info.length());
}

int APRS_getTNC2(String info)
{
    return deliverTnc2(info.c_str(), info.length());
}

void APRS_setFreq(float freq)
{
    // radioHal->setFrequency(freq);
    // radioHal->startReceive();
}

void printHex(uint8_t *data, size_t len)
{
    String str = "HEX: [" + String(len) + "]";
    for (int i = 0; i < len; i++)
    {
        str += "0x" + String((unsigned char)data[i], HEX) + ",";
    }
    log_d("%s", str.c_str());
    str.clear();
}

extern FIFOBuffer rxFifo;
Hdlc hdlcFlag;

void parseBit(uint8_t *raw, size_t len)
{
    uint8_t bit = 0;
    fifo_flush(&rxFifo);
    hdlcFlag.bitIndex = 0;
    hdlcFlag.currentByte = 0;
    hdlcFlag.demodulatedBits = 0;
    hdlcFlag.receiving = false;
    for (size_t i = 0; i < len; i++)
    {
        uint8_t input_byte = raw[i];
        uint8_t output_byte = 0;
        for (int j = 0; j < 8; j++)
        {
            bool current_bit = (input_byte >> j) & 1;
            if (hdlcParse(&hdlcFlag, current_bit, &rxFifo))
            {
                if (fifo_isfull(&rxFifo))
                {
                    fifo_flush(&rxFifo);
                    log_d("FIFO IS FULL");
                }
                ax25_poll(&AX25);
            }
        }
    }
}

void APRS_getHDLC(uint8_t *raw, size_t len)
{
    AX25.frame_len = len;
    memcpy(AX25.buf, raw, len);
    ax25_decode(&AX25);
}

struct RadioReports
{
    fw::radio::Refusals refusals;
    fw::radio::Failures failures;
};

static RadioReports takeReports(const RadioPort &port)
{
    const uint32_t now = millis();
    return {port.link.takeRefusals(now), port.link.takeFailures(now)};
}

// The numbers are those of LinkEvent and LinkState in radio_machine.h and the
// error codes of RadioLib.
static void logReports(const char *radio, const RadioReports &reports)
{
    if (reports.refusals.count)
        log_e("[%s] Refused %u radio events, last event %u in state %u", radio, (unsigned int)reports.refusals.count,
              (unsigned int)reports.refusals.event, (unsigned int)reports.refusals.state);
    if (reports.failures.count)
        log_e("[%s] %u radio errors, last code %d", radio, (unsigned int)reports.failures.count,
              (int)reports.failures.code);
}

// One pass over both radios under radioMutex. Returns true on radio activity.
bool APRS_poll(void)
{
    RadioLock lock(radioMutex);
    if (APRS_radioResting())
        return false;
    {
        // Never wait for an edit or the FIFO worker: keep the previous copy
        // and refresh on a later pass.
        RadioLock fifoGuard(fifoMutex, 0);
        if (fifoGuard)
            radioReadSettings(&settingsSeen, captureSettings);
    }
    bool ret = false;
    for (const RadioPort *port : radioPorts)
        if (port->poll())
            ret = true;
    RadioReports reports[radioCount];
    for (uint8_t i = 0; i < radioCount; ++i)
        reports[i] = takeReports(*radioPorts[i]);
    lock.unlock(); // Writing a log line can block on the serial port.
    static constexpr const char *names[] = {"RF1", "RF2"};
    for (uint8_t i = 0; i < radioCount; ++i)
        logReports(names[i], reports[i]);
    return ret;
}

// void APRS_setCallsign(char *call, int ssid)
// {
//     memset(CALL, 0, 7);
//     int i = 0;
//     while (i < 6 && call[i] != 0)
//     {
//         CALL[i] = call[i];
//         i++;
//     }
//     CALL_SSID = ssid;
// }

// void APRS_setDestination(char *call, int ssid)
// {
//     memset(DST, 0, 7);
//     int i = 0;
//     while (i < 6 && call[i] != 0)
//     {
//         DST[i] = call[i];
//         i++;
//     }
//     DST_SSID = ssid;
// }

// void APRS_setPath1(char *call, int ssid)
// {
//     memset(PATH1, 0, 7);
//     int i = 0;
//     while (i < 6 && call[i] != 0)
//     {
//         PATH1[i] = call[i];
//         i++;
//     }
//     PATH1_SSID = ssid;
// }

// void APRS_setPath2(char *call, int ssid)
// {
//     memset(PATH2, 0, 7);
//     int i = 0;
//     while (i < 6 && call[i] != 0)
//     {
//         PATH2[i] = call[i];
//         i++;
//     }
//     PATH2_SSID = ssid;
// }

// void APRS_setMessageDestination(char *call, int ssid)
// {
//     memset(message_recip, 0, 7);
//     int i = 0;
//     while (i < 6 && call[i] != 0)
//     {
//         message_recip[i] = call[i];
//         i++;
//     }
//     message_recip_ssid = ssid;
// }

// void APRS_setPreamble(unsigned long pre)
// {
//     custom_preamble = pre;
// }

// void APRS_setTail(unsigned long tail)
// {
//     custom_tail = tail;
// }

// void APRS_useAlternateSymbolTable(bool use)
// {
//     if (use)
//     {
//         symbolTable = '\\';
//     }
//     else
//     {
//         symbolTable = '/';
//     }
// }

// void APRS_setSymbol(char sym)
// {
//     symbol = sym;
// }

// void APRS_setLat(char *lat)
// {
//     memset(latitude, 0, 9);
//     int i = 0;
//     while (i < 8 && lat[i] != 0)
//     {
//         latitude[i] = lat[i];
//         i++;
//     }
// }

// void APRS_setLon(char *lon)
// {
//     memset(longtitude, 0, 10);
//     int i = 0;
//     while (i < 9 && lon[i] != 0)
//     {
//         longtitude[i] = lon[i];
//         i++;
//     }
// }

// void APRS_setPower(int s)
// {
//     if (s >= 0 && s < 10)
//     {
//         power = s;
//     }
// }

// void APRS_setHeight(int s)
// {
//     if (s >= 0 && s < 10)
//     {
//         height = s;
//     }
// }

// void APRS_setGain(int s)
// {
//     if (s >= 0 && s < 10)
//     {
//         gain = s;
//     }
// }

// void APRS_setDirectivity(int s)
// {
//     if (s >= 0 && s < 10)
//     {
//         directivity = s;
//     }
// }

// void APRS_printSettings()
// {
//     Serial.println(F("LibAPRS Settings:"));
//     Serial.print(F("Callsign:     "));
//     Serial.print(CALL);
//     Serial.print(F("-"));
//     Serial.println(CALL_SSID);
//     Serial.print(F("Destination:  "));
//     Serial.print(DST);
//     Serial.print(F("-"));
//     Serial.println(DST_SSID);
//     Serial.print(F("Path1:        "));
//     Serial.print(PATH1);
//     Serial.print(F("-"));
//     Serial.println(PATH1_SSID);
//     Serial.print(F("Path2:        "));
//     Serial.print(PATH2);
//     Serial.print(F("-"));
//     Serial.println(PATH2_SSID);
//     Serial.print(F("Message dst:  "));
//     if (message_recip[0] == 0)
//     {
//         Serial.println(F("N/A"));
//     }
//     else
//     {
//         Serial.print(message_recip);
//         Serial.print(F("-"));
//         Serial.println(message_recip_ssid);
//     }
//     Serial.print(F("TX Preamble:  "));
//     Serial.println(custom_preamble);
//     Serial.print(F("TX Tail:      "));
//     Serial.println(custom_tail);
//     Serial.print(F("Symbol table: "));
//     if (symbolTable == '/')
//     {
//         Serial.println(F("Normal"));
//     }
//     else
//     {
//         Serial.println(F("Alternate"));
//     }
//     Serial.print(F("Symbol:       "));
//     Serial.println(symbol);
//     Serial.print(F("Power:        "));
//     if (power < 10)
//     {
//         Serial.println(power);
//     }
//     else
//     {
//         Serial.println(F("N/A"));
//     }
//     Serial.print(F("Height:       "));
//     if (height < 10)
//     {
//         Serial.println(height);
//     }
//     else
//     {
//         Serial.println(F("N/A"));
//     }
//     Serial.print(F("Gain:         "));
//     if (gain < 10)
//     {
//         Serial.println(gain);
//     }
//     else
//     {
//         Serial.println(F("N/A"));
//     }
//     Serial.print(F("Directivity:  "));
//     if (directivity < 10)
//     {
//         Serial.println(directivity);
//     }
//     else
//     {
//         Serial.println(F("N/A"));
//     }
//     Serial.print(F("Latitude:     "));
//     if (latitude[0] != 0)
//     {
//         Serial.println(latitude);
//     }
//     else
//     {
//         Serial.println(F("N/A"));
//     }
//     Serial.print(F("Longtitude:   "));
//     if (longtitude[0] != 0)
//     {
//         Serial.println(longtitude);
//     }
//     else
//     {
//         Serial.println(F("N/A"));
//     }
// }

// void APRS_sendPkt(void *_buffer, size_t length)
// {

//     uint8_t *buffer = (uint8_t *)_buffer;

//     memcpy(dst.call, DST, 6);
//     dst.ssid = DST_SSID;

//     memcpy(src.call, CALL, 6);
//     src.ssid = CALL_SSID;

//     memcpy(path1.call, PATH1, 6);
//     path1.ssid = PATH1_SSID;

//     memcpy(path2.call, PATH2, 6);
//     path2.ssid = PATH2_SSID;

//     path[0] = dst;
//     path[1] = src;
//     path[2] = path1;
//     path[3] = path2;

//     ax25_sendVia(&AX25, path, countof(path), buffer, length);
// }

// // Dynamic RAM usage of this function is 30 bytes
// void APRS_sendLoc(void *_buffer, size_t length)
// {
//     size_t payloadLength = 20 + length;
//     bool usePHG = false;
//     if (power < 10 && height < 10 && gain < 10 && directivity < 9)
//     {
//         usePHG = true;
//         payloadLength += 7;
//     }
//     uint8_t *packet = (uint8_t *)calloc(payloadLength, sizeof(uint8_t));
//     uint8_t *ptr = packet;
//     packet[0] = '=';
//     packet[9] = symbolTable;
//     packet[19] = symbol;
//     ptr++;
//     memcpy(ptr, latitude, 8);
//     ptr += 9;
//     memcpy(ptr, longtitude, 9);
//     ptr += 10;
//     if (usePHG)
//     {
//         packet[20] = 'P';
//         packet[21] = 'H';
//         packet[22] = 'G';
//         packet[23] = power + 48;
//         packet[24] = height + 48;
//         packet[25] = gain + 48;
//         packet[26] = directivity + 48;
//         ptr += 7;
//     }
//     if (length > 0)
//     {
//         uint8_t *buffer = (uint8_t *)_buffer;
//         memcpy(ptr, buffer, length);
//     }

//     APRS_sendPkt(packet, payloadLength);
//     free(packet);
// }

// // Dynamic RAM usage of this function is 18 bytes
// void APRS_sendMsg(void *_buffer, size_t length)
// {
//     if (length > 67)
//         length = 67;
//     size_t payloadLength = 11 + length + 4;

//     uint8_t *packet = (uint8_t *)calloc(payloadLength, sizeof(uint8_t));
//     uint8_t *ptr = packet;
//     packet[0] = ':';
//     int callSize = 6;
//     int count = 0;
//     while (callSize--)
//     {
//         if (message_recip[count] != 0)
//         {
//             packet[1 + count] = message_recip[count];
//             count++;
//         }
//     }
//     if (message_recip_ssid != -1)
//     {
//         packet[1 + count] = '-';
//         count++;
//         if (message_recip_ssid < 10)
//         {
//             packet[1 + count] = message_recip_ssid + 48;
//             count++;
//         }
//         else
//         {
//             packet[1 + count] = 49;
//             count++;
//             packet[1 + count] = message_recip_ssid - 10 + 48;
//             count++;
//         }
//     }
//     while (count < 9)
//     {
//         packet[1 + count] = ' ';
//         count++;
//     }
//     packet[1 + count] = ':';
//     ptr += 11;
//     if (length > 0)
//     {
//         uint8_t *buffer = (uint8_t *)_buffer;
//         memcpy(ptr, buffer, length);
//         memcpy(lastMessage, buffer, length);
//         lastMessageLen = length;
//     }

//     message_seq++;
//     if (message_seq > 999)
//         message_seq = 0;

//     packet[11 + length] = '{';
//     int n = message_seq % 10;
//     int d = ((message_seq % 100) - n) / 10;
//     int h = (message_seq - d - n) / 100;

//     packet[12 + length] = h + 48;
//     packet[13 + length] = d + 48;
//     packet[14 + length] = n + 48;

//     APRS_sendPkt(packet, payloadLength);
//     free(packet);
// }

// void APRS_msgRetry()
// {
//     message_seq--;
//     APRS_sendMsg(lastMessage, lastMessageLen);
// }

int freeMemory()
{
    int free_memory = ESP.getFreeHeap();
    return free_memory;
}

// // ตรวจสอบโดยใช้ Arduino String
// bool isValidToken(const String &s, bool allowEmpty = true) {
//   if (!allowEmpty && s.length() == 0) return false;
//   for (size_t i = 0; i < s.length(); ++i) {
//     char c = s.charAt(i);
//     // ใช้ isAlphaNumeric() ของ Arduino + ตรวจ '-' ด้วย
//     if (!(isAlphaNumeric(c) || c == '-')) return false;
//   }
//   return true;
// }

bool APRS_checkValidCallsign(const char *callsign) {
  // ตรวจสอบความยาว
  size_t len = strlen(callsign);
  if (len < 1 || len > 6) return false;
  // ตรวจสอบตัวอักษร
  return isValidToken(callsign, false);
}
