#include "tx_internal.h"
#include "app/restart.h"
#include "app/statistics.h"
#include "board/power_state.h"
#include "config.h"
#include "core/features.h"
#include "config/second_radio.h"
#include "network/aprs_is.h"
#include "radio/setup.h"
#include <LibAPRSesp.h>
#include <radio_policy.h>
#include <NetworkUdp.h>

NetworkUDP aprsUDP;

txQueueType *txQueue;
static StaticSemaphore_t txQueueLock;
const SemaphoreHandle_t txQueueMutex = xSemaphoreCreateMutexStatic(&txQueueLock);

static DigiHistory digiHistory;

// Called by the poll task before it releases the RF1 transmit slot.
void aprs_tx_callback(bool success)
{
    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    digiHistory.finish(success, millis());
    xSemaphoreGive(txQueueMutex);
}

// Only taskAPRS consumes or cancels entries. Replace a waiting copy using
// the updated path, but do not repeat an in-flight or recently sent packet.
bool suppressDigi(const AX25Msg &packet, const DigiKey &key)
{
    if (!txQueue || !key.length)
        return true;

    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    const bool suppress = digiHistory.suppress(key, millis());
    for (int i = 0; i < PKGTXSIZE; ++i)
    {
        txQueueType &entry = txQueue[i];
        if (entry.Channel != RF_CHANNEL || !entry.digi.matches(key))
            continue;
        // The queued line is still available, so verify all payload bytes too.
        const char *sep = static_cast<const char *>(memchr(entry.Info, ':', entry.length));
        if (!sep || static_cast<size_t>(entry.Info + entry.length - (sep + 1)) != packet.len ||
            memcmp(sep + 1, packet.info, packet.len) != 0)
            continue;
        entry.Channel = 0;
        break;
    }
    xSemaphoreGive(txQueueMutex);
    return suppress;
}

// The channels whose radio has failed, or waits for settings that fit. It keeps one frame
// until it is set up again, which can take the whole age limit of a packet, or never happen.
static uint8_t failedChannels()
{
    const auto failed = [](uint8_t radio) { return APRS_radioStatus(radio).lost || fw::radio::setupHeld(radio); };
    uint8_t channels = failed(1) ? RF_CHANNEL : 0;
    if (fw::feature::rf2 && failed(2))
        channels |= RF2_CHANNEL;
    return channels;
}

// A slot can be reused as soon as the radio has copied its frame. Keep
// power management awake through CAD and transmission after that handoff.
// Nothing stays awake for a failed radio, or for a login that may never come.
bool txIdle()
{
    const uint8_t failed = failedChannels();
    const bool uplink = aprsUplinkActive();
    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    bool idle = true;
    for (int i = 0; txQueue && i < PKGTXSIZE; ++i)
    {
        if ((txQueue[i].Channel & ~failed) && (uplink || !txQueue[i].heard))
        {
            idle = false;
            break;
        }
    }
    xSemaphoreGive(txQueueMutex);
    if (const RadioConfig *const second = secondRadio(config); second && second->en && APRS_txUnderWay(2))
        return false;
    return idle && (!config.rf.en || !APRS_txUnderWay(1));
}

void keepLostInSleep()
{
    uint16_t waiting = 0;
    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    for (int i = 0; txQueue && i < PKGTXSIZE; ++i)
        waiting += txQueue[i].Channel != 0;
    xSemaphoreGive(txQueueMutex);
    txLostInSleep = waiting;
}

void countLostInSleep()
{
    status.dropCount += txLostInSleep;
    txLostInSleep = 0;
}

static bool heardMayWait()
{
    int waiting = 0;
    for (int i = 0; i < PKGTXSIZE; ++i)
        waiting += txQueue[i].Channel && txQueue[i].heard;
    return waiting < PKGTXSIZE / 2;
}

static bool push(const char *info, size_t len, int dly, uint8_t Ch, const DigiKey *digi, bool heard)
{
    // Queue consumers also read Info as a NUL-terminated TNC2 line.
    if (len >= sizeof(txQueue[0].Info))
    {
        status.dropCount++;
        log_w("TX: TNC2 line exceeds queue capacity (%u bytes)", len);
        return false;
    }
    if (!info || !memchr(info, '>', len))
        return false;
    Ch &= RF_CHANNEL | INET_CHANNEL | (fw::feature::rf2 ? RF2_CHANNEL : 0);
    if (!txQueue || !Ch)
        return false;

    static int nextWrite = 0;
    bool queued = false;
    const bool uplink = aprsUplinkActive();
    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    const bool room = !heard || uplink || heardMayWait();
    for (int n = 0; room && n < PKGTXSIZE; ++n)
    {
        const int i = (nextWrite + n) % PKGTXSIZE;
        if (!txQueue[i].Channel)
        {
            txQueueType &entry = txQueue[i];
            memcpy(entry.Info, info, len);
            entry.Info[len] = 0;
            entry.length = len;
            entry.Delay = dly > 0 ? dly : 0;
            entry.timeStamp = millis();
            entry.digi = digi ? *digi : DigiKey{};
            entry.heard = heard;
            entry.Channel = Ch;
            nextWrite = (i + 1) % PKGTXSIZE;
            queued = true;
            break;
        }
    }
    xSemaphoreGive(txQueueMutex);
    if (!queued)
        log_w("TX queue full");
    return queued;
}

bool pkgTxPush(const char *info, size_t len, int dly, uint8_t Ch, const DigiKey *digi)
{
    return push(info, len, dly, Ch, digi, false);
}

bool pkgTxPushHeard(const char *info, size_t len) { return push(info, len, 0, INET_CHANNEL, nullptr, true); }

enum class UplinkResult : uint8_t { Sent, Retry, Dropped };

static UplinkResult sendQueuedInternet(const txQueueType &entry)
{
    if (config.aprs_port != 24580 && (entry.Info[0] == '0' || entry.Info[0] == '1'))
    {
        // CB is one-shot. A local failure consumes the destination but
        // must not count as a packet forwarded from RF.
        char packet[400];
        const int size = snprintf(packet, sizeof(packet), "user APRSCB pass 9123\n%s\r\n", entry.Info);
        if (size <= 0 || size_t(size) >= sizeof(packet) ||
            !aprsUDP.beginPacket("aprs.nakhonthai.net", 8081) ||
            aprsUDP.write(reinterpret_cast<const uint8_t *>(packet), size) != size_t(size) ||
            !aprsUDP.endPacket())
        {
            log_d("APRS-CB UDP send failed");
            return UplinkResult::Dropped;
        }
    }
    else if (!aprsWriteLine(entry.Info, entry.length))
        return UplinkResult::Retry;
    log_d("TX->INET: %s", entry.Info);
    return UplinkResult::Sent;
}

static bool transmits(const RadioConfig &radio) { return radio.en && radio.mode != RF_MODE_AIS; }

// Settings on their way decide nothing: the packet waits for them.
static bool refusesPackets(uint8_t channel, const RadioConfig &radio)
{
    const fw::radio::SameSettings same(channel);
    return same && !transmits(radio);
}

// Never asked without a second radio.
static bool secondRadioBusy()
{
    if constexpr (fw::feature::rf2)
        return APRS_rf2TxBusy();
    else
        return true;
}

// The library encodes with the settings of the last setup. While the stored ones are
// others, the packet waits for the next setup, and in a rest for its end: false leaves it
// for a later pass. Before a restart nothing may follow the frame on air.
static bool handToRadio(uint8_t channel, const RadioConfig &radio, txQueueType &entry)
{
    // Keep packets in the bounded application queue until a poll task can take them.
    if (!radioPollStarted || systemRebootPending || radiosHeld || APRS_radioResting())
        return false;
    const fw::radio::SameSettings same(channel);
    if (!same || !transmits(radio))
        return false;
    if constexpr (fw::feature::rf2)
    {
        if (channel == 2)
        {
            APRS_sendTNC2Pkt2((uint8_t *)entry.Info, entry.length, entry.timeStamp);
            return true;
        }
    }
    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    digiHistory.begin(entry.digi);
    xSemaphoreGive(txQueueMutex);
    APRS_sendTNC2Pkt((uint8_t *)entry.Info, entry.length, entry.timeStamp);
    return true;
}

// The servers of APRS-IS filter copies of a packet for 30 s. A packet heard on RF that
// reached them later would come out once more after the copy of another IGate.
static constexpr uint32_t heardAgeLimitMs = 25000;

static bool tooOld(const txQueueType &entry, uint32_t now)
{
    return entry.heard ? now - entry.timeStamp > heardAgeLimitMs : fw::radio::txExpired(now, entry.timeStamp);
}

// The packets for a failed radio wait in the queue as long as there is a free slot. In
// a full queue the oldest of them gives up that radio, so the others go on.
static void makeRoom(uint8_t failed)
{
    txQueueType *oldest = nullptr;
    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    for (int i = 0; i < PKGTXSIZE; ++i)
    {
        txQueueType &entry = txQueue[i];
        if (!entry.Channel)
        {
            oldest = nullptr;
            break;
        }
        if ((entry.Channel & failed) && (!oldest || static_cast<int32_t>(entry.timeStamp - oldest->timeStamp) < 0))
            oldest = &entry;
    }
    if (oldest)
        oldest->Channel &= ~failed;
    xSemaphoreGive(txQueueMutex);
}

void pkgTxSend()
{
    static uint32_t lastRfTxTime = 0;
    // Rotate after RF handoff so a newly reused low slot cannot starve an
    // older packet while the radio can accept only one packet per pass.
    static int nextSlot = 0;
    const int start = nextSlot;
    const uint8_t failed = failedChannels();
    // A radio that rests can take as long.
    const uint8_t late = APRS_radioResting() ? static_cast<uint8_t>(~INET_CHANNEL) : failed;
    for (int n = 0; txQueue && n < PKGTXSIZE; ++n)
    {
        const int i = (start + n) % PKGTXSIZE;
        txQueueType &entry = txQueue[i];
        xSemaphoreTake(txQueueMutex, portMAX_DELAY);
        const uint8_t original = entry.Channel;
        xSemaphoreGive(txQueueMutex);
        if (!original)
            continue;

        // Only taskAPRS clears pending bits. Keep the slot occupied until
        // handoff completes, without holding the queue mutex across I/O.
        uint8_t pending = original;
        bool uplinked = false;
        const uint32_t now = millis();
        if (tooOld(entry, now))
            pending = 0;
        else if (now - entry.timeStamp <= entry.Delay)
            continue;

        if ((pending & RF_CHANNEL) && refusesPackets(1, config.rf))
            pending &= ~RF_CHANNEL;
        if (!config.igate_en)
            pending &= ~INET_CHANNEL;
        // Preserve RF-first ordering for packets routed to both outputs, unless RF1 is late.
        if ((pending & INET_CHANNEL) && !(pending & RF_CHANNEL & ~late) && aprsUplinkActive())
        {
            const UplinkResult result = sendQueuedInternet(entry);
            uplinked = result == UplinkResult::Sent;
            if (result != UplinkResult::Retry)
                pending &= ~INET_CHANNEL;
            if (!entry.heard && result == UplinkResult::Dropped)
                ++status.dropCount;
        }
        if ((pending & RF_CHANNEL) && !ax25_stateTx &&
            (uint32_t)(millis() - lastRfTxTime) >= config.tx_timeslot &&
            handToRadio(1, config.rf, entry))
        {
            log_d("TX->RF: %s", entry.Info);
            // Encoding may reject the frame before the poll task sees it.
            if (!ax25_stateTx)
                aprs_tx_callback(false);
            if (config.trk_en)
                timeSleep.store(millis() + 5000);
            pending &= ~RF_CHANNEL;
            lastRfTxTime = millis();
            nextSlot = (i + 1) % PKGTXSIZE;
        }
        if (const RadioConfig *const second = secondRadio(config))
        {
            static uint32_t lastRf2TxTime = 0;
            if ((pending & RF2_CHANNEL) && refusesPackets(2, *second))
                pending &= ~RF2_CHANNEL;
            if ((pending & RF2_CHANNEL) && !secondRadioBusy() &&
                (uint32_t)(millis() - lastRf2TxTime) >= config.tx_timeslot &&
                handToRadio(2, *second, entry))
            {
                log_d("TX->RF2: %s", entry.Info);
                pending &= ~RF2_CHANNEL;
                lastRf2TxTime = millis();
                nextSlot = (i + 1) % PKGTXSIZE;
            }
        }
        if (entry.heard && !pending)
            ++(uplinked ? status.rf2inet : status.dropCount);
        if (pending != original)
        {
            xSemaphoreTake(txQueueMutex, portMAX_DELAY);
            entry.Channel = pending;
            xSemaphoreGive(txQueueMutex);
        }
    }
    if (txQueue && failed)
        makeRoom(failed);
}
