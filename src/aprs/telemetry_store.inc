int tlmList_Find(char *call)
{
    int i;
    // Prefer an exact match so "CALL" does not pick up the entry of "CALL-9".
    for (i = 0; i < TLMLISTSIZE; i++)
    {
        if (strcmp(Telemetry[i].callsign, call) == 0)
            return i;
    }
    for (i = 0; i < TLMLISTSIZE; i++)
    {
        if (strstr(Telemetry[i].callsign, call) != NULL)
            return i;
    }
    return -1;
}

int tlmListOld()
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
        if (Telemetry[i].time > now())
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

int tlmListUpdate(struct pbuf_t *aprs, const char *name)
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
        idx = tlmListOld();
        if (idx < 0)
            return -1;
        memset(&Telemetry[idx], 0, sizeof(TelemetryType));
        tlmNameCopy(Telemetry[idx].callsign, sizeof(Telemetry[idx].callsign), name);
    }
    Telemetry[idx].time = now();

    if (aprs->flags & F_UNIT)
    {
        memcpy(Telemetry[idx].UNIT, aprs->tlm_unit.val, sizeof(Telemetry[idx].UNIT));
        for (int i = 0; i < 5; i++)
            tlmCleanUnit(Telemetry[idx].UNIT[i]);
    }
    else if (aprs->flags & F_PARM)
    {
        memcpy(Telemetry[idx].PARM, aprs->tlm_parm.val, sizeof(Telemetry[idx].PARM));
        for (int i = 0; i < 5; i++)
            tlmCleanParm(Telemetry[idx].PARM[i]);
    }
    else if (aprs->flags & F_EQNS)
    {
        for (int i = 0; i < 15; i++)
            Telemetry[idx].EQNS[i] = aprs->tlm_eqns.val[i];
        Telemetry[idx].EQNS_FLAG = true;
    }
    else if (aprs->flags & F_BITS)
    {
        Telemetry[idx].BITS_FLAG = aprs->telemetry.bitsFlag;
    }
    else if (hasValue)
    {
        for (int i = 0; i < 5; i++)
        {
            Telemetry[idx].VAL[i] = aprs->telemetry.val[i];
            Telemetry[idx].RAW[i] = aprs->telemetry.val[i];
        }
        Telemetry[idx].BITS = aprs->telemetry.bits;
        Telemetry[idx].bits_valid = aprs->telemetry.bits_set;
        Telemetry[idx].seq = aprs->telemetry.seq;
        Telemetry[idx].ch_mask = (aprs->flags & F_B91TLM)
                                     ? (uint8_t)((1u << aprs->b91_ch) - 1u)
                                     : 0x1F;
        if (Telemetry[idx].ch_mask == 0)
            Telemetry[idx].ch_mask = 0x01;
    }
    return idx;
}
