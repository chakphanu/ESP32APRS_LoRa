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

int pkgList_Find(char *call)
{
    int i;
    for (i = 0; i < PKGLISTSIZE; i++)
    {
        if (strstr(pkgList[(int)i].calsign, call) != NULL)
            return i;
    }
    return -1;
}

int pkgList_Find(char *call, uint16_t type)
{
    int i;
    for (i = 0; i < PKGLISTSIZE; i++)
    {
        if (pkgList[i].type == type)
        {
            if (strstr(pkgList[i].calsign, call) != NULL)
            {
                return i;
            }
        }
    }
    return -1;
}

int pkgList_Find(char *call, char *object, uint16_t type)
{
    int i;
    for (i = 0; i < PKGLISTSIZE; i++)
    {
        if (pkgList[i].type == type)
        {
            if (strnstr(pkgList[i].calsign, call, strlen(call)) != NULL)
            {
                if (strnstr(pkgList[i].object, object, strlen(object)) != NULL)
                    return i;
            }
        }
    }
    return -1;
}

int pkgListOld()
{
    int i, ret = -1;
    time_t minimum = time(NULL) + 86400; // pkgList[0].time;
    for (i = 0; i < PKGLISTSIZE; i++)
    {
        if (pkgList[(int)i].time < minimum)
        {
            minimum = pkgList[(int)i].time;
            ret = i;
        }
    }
    return ret;
}

void sort(pkgListType a[], int size)
{
    pkgListType t;
    char *ptr1;
    char *ptr2;
    char *ptr3;
    ptr1 = (char *)&t;
    // #ifdef BOARD_HAS_PSRAM
    //     while (psramBusy)
    //         delay(1);
    //     psramBusy = true;
    // #endif
    for (int i = 0; i < (size - 1); i++)
    {
        for (int o = 0; o < (size - (i + 1)); o++)
        {
            if (a[o].time < a[o + 1].time)
            {
                ptr2 = (char *)&a[o];
                ptr3 = (char *)&a[o + 1];
                memcpy(ptr1, ptr2, sizeof(pkgListType));
                memcpy(ptr2, ptr3, sizeof(pkgListType));
                memcpy(ptr3, ptr1, sizeof(pkgListType));
            }
        }
    }
    // psramBusy = false;
}

void sortPkgDesc(pkgListType a[], int size)
{
    pkgListType t;
    char *ptr1;
    char *ptr2;
    char *ptr3;
    ptr1 = (char *)&t;
    // #ifdef BOARD_HAS_PSRAM
    //     while (psramBusy)
    //         delay(1);
    //     psramBusy = true;
    // #endif
    for (int i = 0; i < (size - 1); i++)
    {
        for (int o = 0; o < (size - (i + 1)); o++)
        {
            if (a[o].pkg < a[o + 1].pkg)
            {
                ptr2 = (char *)&a[o];
                ptr3 = (char *)&a[o + 1];
                memcpy(ptr1, ptr2, sizeof(pkgListType));
                memcpy(ptr2, ptr3, sizeof(pkgListType));
                memcpy(ptr3, ptr1, sizeof(pkgListType));
            }
        }
    }
    // psramBusy = false;
}

pkgListType getPkgList(int idx)
{
    pkgListType ret;
    // #ifdef BOARD_HAS_PSRAM
    //     while (psramBusy)
    //         delay(1);
    //     psramBusy = true;
    // #endif
    memset(&ret, 0, sizeof(pkgListType));
    if (idx < PKGLISTSIZE)
        memcpy(&ret, &pkgList[idx], sizeof(pkgListType));
    // psramBusy = false;
    return ret;
}

// rf holds the RF info captured with the frame in the receive queue; when NULL
// (INET/external TNC callers) the rssi/snr/freqErr/rfch globals are used.
int pkgListUpdate(char *call, char *raw, uint16_t type, bool channel, const rfRxInfoType *rf = NULL)
{
    size_t len;
    if (*call == 0)
    {
        log_d("call Fail!");
        return -1;
    }
    if (*raw == 0)
    {
        log_d("raw Fail!");
        return -1;
    }

    // int start_info = strchr(':',0);

    char callsign[11];
    char object[11];
    size_t sz = strlen(call);
    memset(callsign, 0, 11);
    if (sz > 10)
        sz = 10;
    // strncpy(callsign, call, sz);
    memcpy(callsign, call, sz);

    // if(APRS_checkValidCallsign(callsign)==false){
    //     log_d("CheckValidCall Fail!");
    //     return -1;
    // }
    if (!isValidToken(callsign, false))
    {
        log_d("CheckValidCall Fail!");
        return -1;
    }

    int i = -1;

    memset(object, 0, sizeof(object));
    if (type & FILTER_ITEM)
    {
        int x = 0;
        char *body = strchr(raw, ':');
        if (body != NULL)
        {
            body += 2;

            for (int z = 0; z < 9 && body[z] != '!' && body[z] != '_'; z++)
            {
                if (body[z] < 0x30 || body[z] > 0x7A)
                {
#if (CORE_DEBUG_LEVEL > 0)
                    log_d("\titem name has unprintable characters");
#endif
                    break; /* non-printable */
                }
                object[x++] = body[z];
            }
            object[x] = 0;
        }
        i = pkgList_Find(callsign, object, type);
    }
    else if (type & FILTER_OBJECT)
    {
        int x = 0;
        char *body = strchr(raw, ':');
        // log_d("body=%s",body);
        if (body != NULL)
        {
            body += 2;
            for (int z = 0; z < 9; z++)
            {
                if (body[z] < 0x30 || body[z] > 0x7A)
                {
#if (CORE_DEBUG_LEVEL > 0)
                    log_d("\tobject name has unprintable characters");
#endif
                    break; // non-printable
                }
                object[x++] = body[z];
                // if (raw[i] != ' ')
                //     namelen = i;
            }
            object[x] = 0;
        }
        i = pkgList_Find(callsign, object, type);
    }
    else
    {
        i = pkgList_Find(callsign, type);
    }

    if (i > PKGLISTSIZE)
    {
        psramBusy = false;
        log_d("pkgListSize>%d", PKGLISTSIZE);
        return -1;
    }
    bool pkgStored = false;
    if (i > -1)
    { // Found call in old pkg
        if ((channel == 1) || (channel == pkgList[i].channel))
        {
            pkgStored = true;
            pkgList[i].time = time(NULL);
            pkgList[i].pkg++;
            pkgList[i].type = type;
            // memcpy(pkgList[i].object,object,sizeof(object));
            if (channel == 0)
            {
                pkgList[i].rssi = rf ? rf->rssi : rssi;
                pkgList[i].snr = rf ? rf->snr : snr;
                pkgList[i].freqErr = rf ? rf->freqErr : freqErr;
                pkgList[i].rfch = rf ? rf->rfch : rfch;
            }
            else
            {
                // Keep rfch current: 0 marks a packet that did not arrive over an
                // internal radio (APRS-IS or an external TNC), so the web UI can
                // report the real reception channel of the stored packet.
                pkgList[i].rfch = 0;
                pkgList[i].rssi = -140;
                pkgList[i].snr = 0;
                pkgList[i].freqErr = 0;
            }
            len = strlen(raw);
            pkgList[i].length = len + 1;
            if (pkgList[i].raw != NULL)
            {
                pkgList[i].raw = (char *)realloc(pkgList[i].raw, pkgList[i].length);
            }
            else
            {
                pkgList[i].raw = (char *)calloc(pkgList[i].length, sizeof(char));
            }
            if (pkgList[i].raw)
            {
                memset(pkgList[i].raw, 0, pkgList[i].length);
                memcpy(pkgList[i].raw, raw, len);
                pkgList[i].raw[len] = 0;
#if (CORE_DEBUG_LEVEL > 0)
                log_d("Update: pkgList_idx=%d callsign:%s object:%s", i, callsign, object);
#endif
            }
        }
    }
    else
    {
        i = pkgListOld(); // Search free in array
        if (i > PKGLISTSIZE || i < 0)
        {
            psramBusy = false;
            log_d("pkgListSize>%d", PKGLISTSIZE);
            return -1;
        }
        // memset(&pkgList[i], 0, sizeof(pkgListType));
        pkgStored = true;
        pkgList[i].channel = channel;
        pkgList[i].time = time(NULL);
        pkgList[i].pkg = 1;
        pkgList[i].type = type;
        if (strlen(object) > 3)
        {
            memcpy(pkgList[i].object, object, 9);
            pkgList[i].object[9] = 0;
        }
        else
        {
            memset(pkgList[i].object, 0, sizeof(pkgList[i].object));
        }
        if (channel == 0)
        {
            pkgList[i].rssi = rf ? rf->rssi : rssi;
            pkgList[i].snr = rf ? rf->snr : snr;
            pkgList[i].freqErr = rf ? rf->freqErr : freqErr;
            pkgList[i].rfch = rf ? rf->rfch : rfch;
        }
        else
        {
            pkgList[i].rssi = -140;
            pkgList[i].snr = 0;
            pkgList[i].freqErr = 0;
            pkgList[i].rfch = 0;
        }
        // strcpy(pkgList[i].calsign, callsign);
        memset(pkgList[i].calsign, 0, sizeof(pkgList[i].calsign));
        memcpy(pkgList[i].calsign, callsign, strlen(callsign));
        len = strlen(raw);
        pkgList[i].length = len + 1;
        if (pkgList[i].raw != NULL)
        {
            pkgList[i].raw = (char *)realloc(pkgList[i].raw, pkgList[i].length);
        }
        else
        {
            pkgList[i].raw = (char *)calloc(pkgList[i].length, sizeof(char));
        }
        if (pkgList[i].raw)
        {
            memset(pkgList[i].raw, 0, pkgList[i].length);
            memcpy(pkgList[i].raw, raw, len);
            pkgList[i].raw[len] = 0;
#if (CORE_DEBUG_LEVEL > 0)
            log_d("New: pkgList_idx=%d callsign:%s object:%s", i, callsign, object);
#endif
        }
    }
    /* Telemetry data (T#...), telemetry definitions (:PARM./:UNIT./:EQNS./:BITS.)
     * and Base-91 telemetry embedded in a comment update the telemetry table.
     * The table index is kept in the packet so the web UI can show the channel
     * names, units and equation-scaled values. */
    if (pkgStored)
    {
        pkgList[i].tlm = -1;
        const char *info = strchr(raw, ':');
        if (info != NULL)
        {
            info++;
            if ((info[0] == 'T' && info[1] == '#') || strchr(info, '|') != NULL ||
                strstr(info, "PARM.") != NULL || strstr(info, "UNIT.") != NULL ||
                strstr(info, "EQNS.") != NULL || strstr(info, "BITS.") != NULL)
            {
                struct pbuf_t *aprs = (struct pbuf_t *)calloc(1, sizeof(struct pbuf_t));
                if (aprs != NULL)
                {
                    ParseAPRS aprsParse;
                    if (pkgRawToAprs(raw, aprs, aprsParse))
                    {
                        int tlm_idx = tlmListUpdate(aprs, (object[0] != '\0') ? object : callsign);
                        if (tlm_idx >= 0)
                            pkgList[i].tlm = (int8_t)tlm_idx;
                    }
                    free(aprs);
                }
            }
        }
    }
    lastHeard_Flag = true;
    lastHeardTimeout = millis() + 1000;
    return i;
}
