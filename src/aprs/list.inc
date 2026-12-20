// Parses a stored TNC2 packet ("src>dst,path:info") with the APRS parser so the
// telemetry values/definitions of the packet can be read.
static bool pkgRawToAprs(const char *raw, struct pbuf_t *aprs, ParseAPRS &aprsParse)
{
    memset(aprs, 0, sizeof(struct pbuf_t));
    size_t len = strlen(raw);
    if (len > sizeof(aprs->data) - 1)
        len = sizeof(aprs->data) - 1;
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
    return aprsParse.parse_aprs(aprs);
}

// Match the whole call including SSID. A prefix can describe another station.
// Keep the oldest slot as a fallback during the same scan.
static int stationSlotLocked(const char *call, const char *object, uint16_t type,
                             time_t stamp, bool &found)
{
    int oldest = -1;
    time_t minimum = stamp + 86400;
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        const auto &entry = pkgList[i];
        if (entry.type == type && !strcmp(entry.calsign, call) && !strcmp(entry.object, object))
        {
            found = true;
            return i;
        }
        if (entry.time < minimum)
        {
            minimum = entry.time;
            oldest = i;
        }
    }
    found = false;
    return oldest;
}

// Zero means idle. A later request must survive a concurrent consumer.
static std::atomic<uint32_t> lastHeardDue{0};

void requestLastHeard(uint32_t delayMs)
{
    const uint32_t due = millis() + delayMs;
    lastHeardDue.store(due ? due : 1);
}

static bool takeLastHeard(uint32_t tick)
{
    uint32_t due = lastHeardDue.load();
    return due && int32_t(tick - due) >= 0 && lastHeardDue.compare_exchange_strong(due, 0);
}

// Copy into caller storage. The event parser has a smaller buffer than the
// full packet view and only needs its usual bounded prefix.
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
    if (tlm && Telemetry && entry.tlm >= 0 && entry.tlm < TLMLISTSIZE)
        *tlm = Telemetry[entry.tlm];
    else
        out.tlm = -1;
    return true;
}

struct StationRow
{
    time_t time;
    unsigned pkg;
    uint16_t type;
    char calsign[11];
};

// Select only the visible rows. Never move the slots referenced by web URLs.
static int snapshotStations(StationRow (&rows)[6], bool byCount)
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

struct HistoryFree
{
    void operator()(void *ptr) const { free(ptr); }
};

// rf holds the RF info captured with the frame in the receive queue; when NULL
// (INET/external TNC callers) the rssi/snr/freqErr/rfch globals are used.
int pkgListUpdate(const char *call, const char *raw, uint16_t type, bool channel, const rfRxInfoType *rf = NULL)
{
    if (!pkgList || *call == 0)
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

    const char *info = strchr(raw, ':');
    if (info)
        ++info;
    if ((type & (FILTER_ITEM | FILTER_OBJECT)) && info && *info)
    {
        const char *body = info + 1;
        for (size_t i = 0; i < sizeof(object) - 1; ++i)
        {
            if (body[i] < 0x30 || body[i] > 0x7A ||
                ((type & FILTER_ITEM) && body[i] == '_'))
                break;
            object[i] = body[i];
        }
    }

    std::unique_ptr<pbuf_t, HistoryFree> parsed;
    if (info)
    {
        if ((info[0] == 'T' && info[1] == '#') || strchr(info, '|') ||
            strstr(info, "PARM.") || strstr(info, "UNIT.") ||
            strstr(info, "EQNS.") || strstr(info, "BITS."))
        {
            parsed.reset(static_cast<pbuf_t *>(malloc(sizeof(pbuf_t))));
            ParseAPRS parser;
            if (parsed && !pkgRawToAprs(raw, parsed.get(), parser))
                parsed.reset();
        }
    }

    const time_t stamp = time(NULL);
    const time_t tlmStamp = parsed ? now() : 0;
    const size_t bytes = strlen(raw) + 1;
    // Declare before guard so the replaced buffer is freed after unlock.
    std::unique_ptr<char, HistoryFree> replacement;
    for (;;)
    {
        {
            std::lock_guard<fw::TaskMutex> guard(historyMutex);
            bool found;
            const int i = stationSlotLocked(callsign, object, type, stamp, found);
            if (i < 0 || i >= PKGLISTSIZE)
                return -1;
            auto &entry = pkgList[i];
            if (found && !channel && entry.channel != channel)
            {
                requestLastHeard(1000);
                return i;
            }
            const bool reuse = entry.raw && entry.length == bytes;
            if (replacement || reuse)
            {
                if (!reuse)
                {
                    char *old = entry.raw;
                    entry.raw = replacement.release();
                    replacement.reset(old);
                }
                else
                    memcpy(entry.raw, raw, bytes);
                entry.length = bytes;
                if (!found)
                {
                    entry.channel = channel;
                    entry.pkg = 0;
                    memcpy(entry.object, object, sizeof(entry.object));
                    memcpy(entry.calsign, callsign, sizeof(entry.calsign));
                }
                entry.time = stamp;
                ++entry.pkg;
                entry.type = type;
                entry.rssi = channel ? -140 : (rf ? rf->rssi : rssi);
                entry.snr = channel ? 0 : (rf ? rf->snr : snr);
                entry.freqErr = channel ? 0 : (rf ? rf->freqErr : freqErr);
                entry.rfch = channel ? 0 : (rf ? rf->rfch : rfch);
                entry.tlm = parsed ? updateTelemetryLocked(parsed.get(), object[0] ? object : callsign, tlmStamp) : -1;
                requestLastHeard(1000);
                return i;
            }
        }
        // Re-select under the mutex. A second producer may have replaced the slot.
        replacement.reset(static_cast<char *>(malloc(bytes)));
        if (!replacement)
            return -1;
        memcpy(replacement.get(), raw, bytes);
    }
}
