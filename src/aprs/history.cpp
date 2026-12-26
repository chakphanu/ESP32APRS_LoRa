#include "aprs/history.h"
#include "history_storage.h"
#include "app/memory_ledger.h"
#include "aprs/packet_type.h"
#include <Arduino.h>
#include <AX25.h>
#include <TimeLib.h>
#include <parse_aprs.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

fw::TaskMutex fw::aprs::historyMutex;
// Allocated at each boot, so not in the RTC memory of the other tables.
fw::aprs::HeardSignal *heardSignals;

using fw::aprs::historyMutex;
using fw::aprs::TelemetryOwner;

// Under historyMutex. The rows keep their text buffers until the restart.
static void noteTextMemory()
{
    fw::memory::Blocks texts;
    for (int i = 0; i < PKGLISTSIZE; ++i)
        texts.add(pkgList[i].raw, pkgList[i].capacity);
    texts.note("Packet history texts");
}

static int tlmListOld(TelemetryType *table, time_t stamp)
{
    int oldest = 0;
    for (int i = 0; i < TLMLISTSIZE; ++i)
    {
        auto &entry = table[i];
        if (!entry.owner.callsign[0])
            return i;
        if (entry.time > stamp)
            entry.time = 0;
        if (entry.time < table[oldest].time)
            oldest = i;
    }
    return oldest;
}

static bool sameTelemetryOwner(const TelemetryOwner &a, const TelemetryOwner &b)
{
    return !strcmp(a.callsign, b.callsign) && a.kind == b.kind && !strcmp(a.name, b.name);
}

static int tlmListFindOwner(const TelemetryType *table, const TelemetryOwner &owner)
{
    for (int i = 0; i < TLMLISTSIZE; ++i)
        if (sameTelemetryOwner(table[i].owner, owner))
            return i;
    return -1;
}

// Invalidate every history reference before reusing an occupied cache slot.
// All slot assignment and invalidation happen under historyMutex.
static void invalidateTelemetryLocked(int idx)
{
    if (!pkgList)
        return;
    for (int i = 0; i < PKGLISTSIZE; ++i)
        if (pkgList[i].tlm == idx)
            pkgList[i].tlm = -1;
}

// Keeps the PARM names short enough for the displays (as the OLED page did).
static void tlmCleanParm(char *parm)
{
    if (strstr(parm, "RxTraffic") != NULL)
        strcpy(parm, "RX");
    if (strstr(parm, "TxTraffic") != NULL)
        strcpy(parm, "TX");
    if (strstr(parm, "RxDrop") != NULL)
        strcpy(parm, "DROP");
    parm[6] = '\0';
}

// Units are at most 3 characters and never contain a slash.
static void tlmCleanUnit(char *unit)
{
    unit[3] = '\0';
    for (int i = 0; i < 3; i++)
    {
        if (unit[i] == '/')
            unit[i] = '\0';
    }
}

static uint8_t canonicalBase91Bits(uint8_t bits)
{
    uint8_t canonical = 0;
    for (unsigned channel = 0; channel < 8; ++channel)
    {
        canonical = (uint8_t)((canonical << 1) | (bits & 1u));
        bits >>= 1;
    }
    return canonical;
}

static void applyTelemetry(TelemetryType &row, const pbuf_t *aprs)
{
    if (aprs->flags & F_UNIT)
    {
        memcpy(row.UNIT, aprs->tlm_unit.val, sizeof(row.UNIT));
        for (int i = 0; i < 5; i++)
            tlmCleanUnit(row.UNIT[i]);
    }
    else if (aprs->flags & F_PARM)
    {
        memcpy(row.PARM, aprs->tlm_parm.val, sizeof(row.PARM));
        for (int i = 0; i < 5; i++)
            tlmCleanParm(row.PARM[i]);
    }
    else if (aprs->flags & F_EQNS)
    {
        for (int i = 0; i < 15; i++)
            row.EQNS[i] = aprs->tlm_eqns.val[i];
        row.EQNS_FLAG = true;
    }
    else if (aprs->flags & F_BITS)
    {
        row.BITS_FLAG = aprs->telemetry.bitsFlag;
    }
    else if (aprs->flags & (F_TLM | F_B91TLM))
    {
        for (int i = 0; i < 5; i++)
        {
            row.VAL[i] = aprs->telemetry.val[i];
            row.RAW[i] = aprs->telemetry.val[i];
        }
        row.bits_valid = aprs->telemetry.bits_set;
        row.BITS = row.bits_valid ? aprs->telemetry.bits : 0;
        if (row.bits_valid && (aprs->flags & F_B91TLM))
            row.BITS = canonicalBase91Bits(row.BITS);
        row.seq = aprs->telemetry.seq;
        row.ch_mask = (aprs->flags & F_B91TLM)
                                     ? (uint8_t)((1u << aprs->b91_ch) - 1u)
                                     : aprs->telemetry.valid;
        if (row.ch_mask == 0 && (aprs->flags & F_B91TLM))
            row.ch_mask = 0x01;
    }
}

static bool hasTelemetry(const pbuf_t &frame)
{
    return frame.flags & (F_TLM | F_B91TLM | F_PARM | F_UNIT | F_EQNS | F_BITS);
}

static int updateTelemetryLocked(const pbuf_t &frame, const TelemetryOwner &owner, time_t stamp,
                                 int hint = -1)
{
    auto *const table = Telemetry;
    if (!table || !hasTelemetry(frame))
        return -1;

    // A history row can refer to a different owner even when its key matches.
    int idx = hint;
    if (idx < 0 || idx >= TLMLISTSIZE || !sameTelemetryOwner(table[idx].owner, owner))
        idx = tlmListFindOwner(table, owner);
    if (idx < 0)
    {
        idx = tlmListOld(table, stamp);
        if (table[idx].owner.callsign[0])
            invalidateTelemetryLocked(idx);
        table[idx] = {};
        table[idx].owner = owner;
    }
    table[idx].time = stamp;
    applyTelemetry(table[idx], &frame);
    return idx;
}

static bool frameOwner(const char *raw, size_t length, const pbuf_t &frame, TelemetryOwner &owner)
{
    const size_t prefix = std::min(length, sizeof(frame.data) - 1);
    return hasTelemetry(frame) &&
        fw::aprs::telemetryOwner(fw::aprs::tnc2Payload(raw, prefix), owner);
}

bool overlayTelemetry(TelemetryType &row, const char *raw, size_t length, const pbuf_t &frame)
{
    TelemetryOwner owner{};
    if (!frameOwner(raw, length, frame, owner))
    {
        row = {};
        return false;
    }
    if (!sameTelemetryOwner(row.owner, owner))
    {
        row = {};
        row.owner = owner;
    }
    applyTelemetry(row, &frame);
    return true;
}

// Rendering an older queued frame must not roll back the station cache.
bool displayTelemetry(TelemetryType &row, const char *raw, size_t length, const pbuf_t &frame)
{
    row = {};
    TelemetryOwner owner{};
    if (!frameOwner(raw, length, frame, owner))
        return false;
    {
        std::lock_guard<fw::TaskMutex> guard(historyMutex);
        const auto *const table = Telemetry;
        const int idx = table ? tlmListFindOwner(table, owner) : -1;
        if (idx >= 0)
            row = table[idx];
    }
    row.owner = owner;
    applyTelemetry(row, &frame);
    for (int i = 0; i < 5; ++i)
        if (!row.PARM[i][0])
            snprintf(row.PARM[i], sizeof(row.PARM[i]), "CH%d", i + 1);
    return (frame.flags & F_TLM) != 0;
}

// Parses a stored TNC2 packet ("src>dst,path:info") with the APRS parser so the
// telemetry values/definitions of the packet can be read.
static bool pkgRawToAprs(const char *raw, size_t len, struct pbuf_t *aprs)
{
    aprs->buf_len = sizeof(aprs->data);
    aprs->packet_len = (int)len;
    memcpy(aprs->data, raw, len);
    aprs->data[len] = '\0';

    const char *pos_gt = strchr(aprs->data, '>');
    const char *pos_colon = strchr(aprs->data, ':');
    if (pos_gt == NULL || pos_colon == NULL || pos_colon <= pos_gt)
        return false;

    const int start_dst = (int)(pos_gt - aprs->data);
    const int start_info = (int)(pos_colon - aprs->data);
    if (start_dst <= 0 || start_info <= start_dst + 1)
        return false;

    const char *pos_comma = strchr(aprs->data, ',');
    int end_ssid = (pos_comma != NULL) ? (int)(pos_comma - aprs->data) : start_info;
    if (end_ssid <= start_dst || end_ssid > start_info)
        end_ssid = start_info;

    const char *pos_dash = strchr(aprs->data + start_dst, '-');
    if (pos_dash != NULL && pos_dash > aprs->data + end_ssid)
        pos_dash = NULL;

    aprs->dstcall_end_or_ssid = (pos_dash != NULL) ? pos_dash : &aprs->data[end_ssid];
    aprs->info_start = &aprs->data[start_info + 1];
    aprs->dstname = &aprs->data[start_dst + 1];
    aprs->dstname_len = end_ssid - start_dst;
    aprs->dstcall_end = &aprs->data[end_ssid];
    aprs->srccall_end = &aprs->data[start_dst];
    return ParseAPRS::parse_aprs(aprs);
}

// Match the whole call including SSID. A prefix can describe another station.
// Each radio has rows of its own, 0 is for what came without one. Without a
// match the oldest row is taken, but the Internet reuses its own rows first, so
// that its traffic takes at most one row of a radio. A free row has time 0 and
// no radio.
static int stationSlotLocked(const char *call, const char *object, uint16_t type,
                             uint8_t rfch, time_t stamp, bool &found)
{
    int oldest = -1, oldestOwn = -1;
    time_t minimum = stamp + 86400, minimumOwn = minimum;
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        const auto &entry = pkgList[i];
        if (entry.type == type && entry.rfch == rfch && !strcmp(entry.calsign, call) &&
            !strcmp(entry.object, object))
        {
            found = true;
            return i;
        }
        if (entry.time < minimum)
        {
            minimum = entry.time;
            oldest = i;
        }
        if (!entry.rfch && entry.time < minimumOwn)
        {
            minimumOwn = entry.time;
            oldestOwn = i;
        }
    }
    found = false;
    return !rfch && oldestOwn >= 0 ? oldestOwn : oldest;
}

static std::atomic<uint32_t> historyVersion{0};

uint32_t packetHistoryVersion() { return historyVersion.load(); }

// Copy into caller storage, cut to its size.
bool snapshotPacket(int idx, pkgListType &out, char *raw, size_t capacity, TelemetryType *tlm)
{
    if (!pkgList || idx < 0 || idx >= PKGLISTSIZE || !raw || !capacity)
        return false;
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    const auto &entry = pkgList[idx];
    if (!entry.raw || !entry.length)
        return false;
    out = entry;
    out.raw = raw;
    if (out.length > capacity)
        out.length = capacity;
    memcpy(raw, entry.raw, out.length);
    raw[out.length - 1] = 0;
    out.tlm = -1;
    if (tlm)
    {
        *tlm = {};
        if (Telemetry && entry.tlm >= 0 && entry.tlm < TLMLISTSIZE &&
            Telemetry[entry.tlm].owner.callsign[0])
        {
            *tlm = Telemetry[entry.tlm];
            out.tlm = entry.tlm;
        }
    }
    return true;
}

// Select only the visible rows. Never move the slots referenced by web URLs.
int snapshotStations(StationRow (&rows)[6], bool byCount)
{
    int count = 0;
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    if (!pkgList)
        return 0;
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        const auto &entry = pkgList[i];
        if (entry.time <= 0)
            continue;
        int pos = count;
        while (pos && (byCount ? rows[pos - 1].pkg < entry.pkg : rows[pos - 1].time < entry.time))
        {
            if (pos < 6)
                rows[pos] = rows[pos - 1];
            --pos;
        }
        if (pos == 6)
            continue;
        auto &row = rows[pos];
        row.time = entry.time;
        row.pkg = entry.pkg;
        row.type = entry.type;
        memcpy(row.calsign, entry.calsign, sizeof(row.calsign));
        row.calsign[10] = 0;
        if (count < 6)
            ++count;
    }
    return count;
}

bool snapshotSignal(const char *call, uint8_t rfch, fw::aprs::HeardSignal &out)
{
    std::lock_guard<fw::TaskMutex> guard(historyMutex);
    const auto *const entry = fw::aprs::findSignal(heardSignals, SIGNALLISTSIZE, call, rfch);
    if (!entry)
        return false;
    out = *entry;
    return true;
}

// All internal RF metadata comes from the queue item, never from a live radio.
int pkgListUpdate(fw::aprs::HistoryWorkspace &workspace, const char *call, const char *raw,
                  uint16_t type, bool channel, const rfRxInfoType *rf)
{
    const bool wrappedRf = !channel && (type & FILTER_THIRDPARTY);
    if ((!pkgList && !wrappedRf) || *call == 0)
    {
        log_d("call Fail!");
        return -1;
    }
    if (*raw == 0)
    {
        log_d("raw Fail!");
        return -1;
    }

    char callsign[11]{};
    char object[10]{};
    memcpy(callsign, call, strnlen(call, sizeof(callsign) - 1));
    if (!isValidToken(callsign, false))
        return -1;

    const size_t bytes = strlen(raw) + 1;
    const size_t prefix = std::min(bytes - 1, sizeof(pbuf_t::data) - 1);
    const auto payload = fw::aprs::tnc2Payload(raw, prefix);
    if (type & (FILTER_ITEM | FILTER_OBJECT))
        fw::aprs::objectName(payload, object);

    TelemetryOwner owner{};
    const pbuf_t *parsed = nullptr;
    if (Telemetry && fw::aprs::mayHaveTelemetry(payload) && fw::aprs::telemetryOwner(payload, owner))
    {
        auto &frame = workspace.frame;
        if (!frame)
        {
            frame.reset(static_cast<pbuf_t *>(malloc(sizeof(pbuf_t))));
            static fw::memory::Blocks parsers; // Of every task that has a workspace.
            std::lock_guard<fw::TaskMutex> guard(historyMutex);
            parsers.add(frame.get(), sizeof(pbuf_t));
            parsers.note("Packet parsers");
        }
        if (frame && pkgRawToAprs(raw, prefix, frame.get()))
            parsed = frame.get();
    }

    const time_t stamp = time(NULL);
    const uint8_t rfch = !channel && rf ? rf->rfch : 0;
    // Also of a third-party packet, which makes no row: its gateway was heard.
    if (rfch)
    {
        const bool digipeated = fw::aprs::hasDigipeated(raw);
        std::lock_guard<fw::TaskMutex> guard(historyMutex);
        fw::aprs::noteSignal(heardSignals, SIGNALLISTSIZE, callsign, *rf, digipeated);
    }

    const time_t tlmStamp = parsed ? now() : 0;
    if (wrappedRf)
    {
        // Preserve RF history/popup policy while updating the inner owner.
        if (parsed)
        {
            std::lock_guard<fw::TaskMutex> guard(historyMutex);
            updateTelemetryLocked(*parsed, owner, tlmStamp);
        }
        return -1;
    }

    // A row keeps its storage for the longest text it has held, in steps that
    // let a few more characters fit. Lengths change with most packets, so an
    // exact size would allocate for most of them.
    constexpr size_t step = 32;
    const size_t capacity = (bytes + step - 1) / step * step;
    // Declare before guard so the replaced buffer is freed after unlock.
    std::unique_ptr<char, fw::aprs::FreeDeleter> replacement;
    for (;;)
    {
        {
            std::lock_guard<fw::TaskMutex> guard(historyMutex);
            bool found;
            const int i = stationSlotLocked(callsign, object, type, rfch, stamp, found);
            if (i < 0 || i >= PKGLISTSIZE)
                return -1;
            auto &entry = pkgList[i];
            const bool fits = entry.raw && entry.capacity >= bytes;
            if (replacement || fits)
            {
                if (!fits)
                {
                    char *old = entry.raw;
                    entry.raw = replacement.release();
                    entry.capacity = capacity;
                    replacement.reset(old);
                    noteTextMemory();
                }
                memcpy(entry.raw, raw, bytes);
                entry.length = bytes;
                entry.channel = channel;
                if (!found)
                {
                    entry.pkg = 0;
                    memcpy(entry.object, object, sizeof(entry.object));
                    memcpy(entry.calsign, callsign, sizeof(entry.calsign));
                }
                entry.time = stamp;
                ++entry.pkg;
                entry.type = type;
                entry.rssi = !channel && rf ? rf->rssi : -140;
                entry.snr = !channel && rf ? rf->snr : 0;
                entry.freqErr = !channel && rf ? rf->freqErr : 0;
                entry.rfch = rfch;
                entry.lora = rfch && rf->lora;
                entry.airtimeMs = !channel && rf ? rf->airtimeMs : 0;
                entry.codingRate = !channel && rf ? rf->codingRate : 0;
                entry.tlm = parsed ? updateTelemetryLocked(*parsed, owner, tlmStamp,
                                                           found ? entry.tlm : -1) : -1;
                ++historyVersion;
                return i;
            }
        }
        // Re-select under the mutex. A second producer may have replaced the slot.
        replacement.reset(static_cast<char *>(malloc(capacity)));
        if (!replacement)
            return -1;
    }
}
