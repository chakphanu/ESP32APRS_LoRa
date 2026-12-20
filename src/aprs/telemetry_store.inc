// Packet rows and telemetry indices form a single consistency boundary.
static fw::TaskMutex historyMutex;

static int tlmListOld(time_t stamp)
{
    int i, ret = 0;
    time_t minimum = Telemetry[0].time;
    for (i = 1; i < TLMLISTSIZE; i++)
    {
        if (Telemetry[i].time < minimum)
        {
            minimum = Telemetry[i].time;
            ret = i;
        }
        if (Telemetry[i].time > stamp)
            Telemetry[i].time = 0;
    }
    return ret;
}

// Copies an APRS name into a Telemetry[] field, trimming the space padding used
// by object/item names (the destination holds 9 characters plus the terminator).
static void tlmNameCopy(char *dest, size_t destSize, const char *name)
{
    size_t n = strlen(name);
    while (n > 0 && name[n - 1] == ' ')
        n--;
    if (n >= destSize)
        n = destSize - 1;
    memcpy(dest, name, n);
    dest[n] = '\0';
}

// Exact match on the stored telemetry name (callsign or object/item name).
static int tlmList_FindName(const char *name)
{
    char key[10];
    tlmNameCopy(key, sizeof(key), name);
    for (int i = 0; i < TLMLISTSIZE; i++)
    {
        if (strcmp(Telemetry[i].callsign, key) == 0)
            return i;
    }
    return -1;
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
        row.BITS = aprs->telemetry.bits;
        row.bits_valid = aprs->telemetry.bits_set;
        row.seq = aprs->telemetry.seq;
        row.ch_mask = (aprs->flags & F_B91TLM)
                                     ? (uint8_t)((1u << aprs->b91_ch) - 1u)
                                     : 0x1F;
        if (row.ch_mask == 0)
            row.ch_mask = 0x01;
    }
}

static int updateTelemetryLocked(const pbuf_t *aprs, const char *name, time_t stamp)
{
    if (aprs == NULL || name == NULL || name[0] == '\0' || Telemetry == NULL)
        return -1;

    const bool hasValue = (aprs->flags & (F_TLM | F_B91TLM)) != 0;
    const bool hasDefine = (aprs->flags & (F_PARM | F_UNIT | F_EQNS | F_BITS)) != 0;
    if (!hasValue && !hasDefine)
        return -1;

    int idx = tlmList_FindName(name);
    if (idx < 0)
    {
        idx = tlmListOld(stamp);
        if (idx < 0)
            return -1;
        memset(&Telemetry[idx], 0, sizeof(TelemetryType));
        tlmNameCopy(Telemetry[idx].callsign, sizeof(Telemetry[idx].callsign), name);
    }
    Telemetry[idx].time = stamp;

    applyTelemetry(Telemetry[idx], aprs);
    return idx;
}

// Rendering an older queued frame must not roll back the station cache.
static bool displayTelemetry(TelemetryType &row, const char *name, const pbuf_t &frame)
{
    {
        std::lock_guard<fw::TaskMutex> guard(historyMutex);
        const int idx = Telemetry ? tlmList_FindName(name) : -1;
        if (idx >= 0)
            row = Telemetry[idx];
    }
    applyTelemetry(row, &frame);
    for (int i = 0; i < 5; ++i)
        if (!row.PARM[i][0])
            snprintf(row.PARM[i], sizeof(row.PARM[i]), "CH%d", i + 1);
    return (frame.flags & F_TLM) != 0;
}
