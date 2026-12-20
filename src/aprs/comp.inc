float conv_coords(float in_coords)
{
    // Initialize the location.
    float f = in_coords;
    // Get the first two digits by turning f into an integer, then doing an integer divide by 100;
    // firsttowdigits should be 77 at this point.
    int firsttwodigits = ((int)f) / 100; // This assumes that f < 10000.
    float nexttwodigits = f - (float)(firsttwodigits * 100);
    float theFinalAnswer = (float)(firsttwodigits + nexttwodigits / 60.0);
    return theFinalAnswer;
}

void DD_DDDDDtoDDMMSS(float DD_DDDDD, int *DD, int *MM, int *SS)
{
    int32_t total = (int32_t)(fabsf(DD_DDDDD) * 6000.0f + 0.5f);
    *DD = total / 6000;
    *MM = (total % 6000) / 100;
    *SS = total % 100;
}

String compress_position(double nowLat, double nowLng, int alt_feed, double course, uint16_t spdKnot, char table, char symbol, bool gps)
{
    String str_comp = "";

    char aprs_position[16];
    memset(aprs_position, 0, sizeof(aprs_position));

    // APRS compressed position (APRS 1.0.1 spec, Appendix A)
    // Direct formula avoids the double -> DMM_string -> semicircles roundtrip that
    // causes ~1.66 km errors when decimal minutes truncate to imm=100 carry.
    long lat_val = (long)((90.0 - nowLat) * 380926.0 + 0.5);
    long lon_val = (long)((180.0 + nowLng) * 190463.0 + 0.5);
    if (lat_val < 0L) lat_val = 0L;
    if (lat_val > 68574960L) lat_val = 68574960L; // 91^4 - 1
    if (lon_val < 0L) lon_val = 0L;
    if (lon_val > 68574960L) lon_val = 68574960L;

    long tmp = lat_val;
    aprs_position[0] = '!' + tmp / 753571; tmp %= 753571; // 91^3
    aprs_position[1] = '!' + tmp / 8281;   tmp %= 8281;   // 91^2
    aprs_position[2] = '!' + tmp / 91;
    aprs_position[3] = '!' + tmp % 91;

    tmp = lon_val;
    aprs_position[4] = '!' + tmp / 753571; tmp %= 753571;
    aprs_position[5] = '!' + tmp / 8281;   tmp %= 8281;
    aprs_position[6] = '!' + tmp / 91;
    aprs_position[7] = '!' + tmp % 91;

    // Encode heading (course/4) and speed
    int c = (int)(course / 4.0);
    if (c < 0)
        c = 0;
    if (c > 90)
        c = 90; // cap into valid range

    // compute speed index (same formula as before) but cap it
    int s = 0;
    if (spdKnot > 0)
    {
        double tmp = log((double)spdKnot + 1.0) / log(1.08);
        if (tmp < 0)
            tmp = 0;
        s = (int)tmp;
    }
    else
    {
        s = 0;
    }
    if (s < 0)
        s = 0;
    if (s > 90)
        s = 90; // cap into safe range

    if ((spdKnot <= 5) && (alt_feed > 0) && config.trk_altitude)
    {
        if (gps)
        {
            // Send Altitude
            aprs_position[11] = (char)('!' + 0x30); // t current,GGA
            int alt = (int)alt_feed;
            int cs = 0;
            if (alt > 0)
            {
                cs = (int)(log((double)alt) / log(1.002));
            }
            if (cs < 0)
                cs = 0;
            int cc = cs / 91;
            int ss = cs - (cc * 91);
            if (ss > 90)
                ss = 90;
            if (cc > 90)
                cc = 90;
            aprs_position[9] = (char)('!' + cc);
            aprs_position[10] = (char)('!' + ss);
        }
        else
        {
            // Send Range
            aprs_position[11] = (char)('!' + 0x00);
            aprs_position[9] = '{'; // special case as original
            if (!config.rf_power)
            {
                s = 10;
            }
            else
            {
                s = 30;
            }
            if (s > 90)
                s = 90;
            aprs_position[10] = (char)('!' + s);
        }
    }
    else
    {
        // Normal: course and speed
        aprs_position[9] = (char)('!' + c);
        aprs_position[10] = (char)('!' + s);

        if (gps)
        {
            aprs_position[11] = (char)('!' + 0x20 + 0x18 + 0x06);
        }
        else
        {
            aprs_position[11] = (char)('!' + 0x00 + 0x18 + 0x06);
        }
    }

    aprs_position[12] = 0;     // terminator
    aprs_position[8] = symbol; // symbol code at index 8

    // Compose final: table char + compressed 12 bytes
    str_comp = String(table) + String(aprs_position);
    return str_comp;
}

// String compress_position(double nowLat, double nowLng, int alt_feed, double course, uint16_t spdKnot, char table, char symbol, bool gps)

String compressMicE(char *destCallsign, float lat, float lon, uint16_t heading, uint16_t speed, uint8_t type, uint8_t *telem, size_t telemLen, char *grid, char *status, int32_t alt, char table, char symbol)
{
    String strRet = "";
    // sanity checks first
    if (((telemLen == 0) && (telem != NULL)) || ((telemLen != 0) && (telem == NULL)))
    {
        return strRet;
    }

    if ((telemLen != 0) && (telemLen != 2) && (telemLen != 5))
    {
        return strRet;
    }

    if ((telemLen > 0) && ((grid != NULL) || (status != NULL) || (alt != RADIOLIB_APRS_MIC_E_ALTITUDE_UNUSED)))
    {
        // can't have both telemetry and status
        return strRet;
    }

    // prepare buffers
    // char destCallsign[7];
    char info[200];
    size_t infoPos = 0;

    // the following is based on APRS Mic-E implementation by https://github.com/omegat
    // as discussed in https://github.com/jgromes/RadioLib/issues/430

    // convert float lat/lon to integer hundredths-of-minutes to avoid float
    // truncation errors at minute boundaries (e.g. 13.7333 degrees -> 43.9998' truncates to 43 not 44)
    float lat_abs = abs(lat);
    int32_t lat_total = (int32_t)(lat_abs * 6000.0f + 0.5f);
    int lat_deg = lat_total / 6000;
    int lat_min = (lat_total % 6000) / 100;
    int lat_hun = lat_total % 100;

    float lon_abs = abs(lon);
    int32_t lon_total = (int32_t)(lon_abs * 6000.0f + 0.5f);
    int32_t lon_deg = lon_total / 6000;
    int32_t lon_min = (lon_total % 6000) / 100;
    int32_t lon_hun = lon_total % 100;

    destCallsign[0] = lat_deg / 10;
    destCallsign[1] = lat_deg % 10;
    destCallsign[2] = lat_min / 10;
    destCallsign[3] = lat_min % 10;
    destCallsign[4] = lat_hun / 10;
    destCallsign[5] = lat_hun % 10;

    // next, add the extra bits
    if (type & 0x04)
    {
        destCallsign[0] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (type & 0x02)
    {
        destCallsign[1] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (type & 0x01)
    {
        destCallsign[2] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (lat >= 0)
    {
        destCallsign[3] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (lon_deg >= 100 || lon_deg < 10)
    {
        destCallsign[4] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (lon < 0)
    {
        destCallsign[5] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    destCallsign[6] = '\0';

    // now convert to Mic-E characters to get the "callsign"
    for (uint8_t i = 0; i < 6; i++)
    {
        if (destCallsign[i] <= 9)
        {
            destCallsign[i] += '0';
        }
        else
        {
            destCallsign[i] += ('A' - 10);
        }
    }

    // setup the information field
    info[infoPos++] = RADIOLIB_APRS_MIC_E_GPS_DATA_CURRENT;

    // encode the longtitude
    if (lon_deg <= 9)
    {
        info[infoPos++] = lon_deg + 118;
    }
    else if (lon_deg <= 99)
    {
        info[infoPos++] = lon_deg + 28;
    }
    else if (lon_deg <= 109)
    {
        info[infoPos++] = lon_deg + 8;
    }
    else
    {
        info[infoPos++] = lon_deg - 72;
    }

    if (lon_min <= 9)
    {
        info[infoPos++] = lon_min + 88;
    }
    else
    {
        info[infoPos++] = lon_min + 28;
    }

    info[infoPos++] = lon_hun + 28;

    // now the speed and heading - this gets really weird
    int32_t speed_hun_ten = speed / 10;
    int32_t speed_uni = speed % 10;
    int32_t head_hun = heading / 100;
    int32_t head_ten_uni = heading % 100;

    info[infoPos++] = speed_hun_ten + 'l';

    info[infoPos++] = speed_uni * 10 + head_hun + 32;
    info[infoPos++] = head_ten_uni + 28;
    info[infoPos++] = symbol;
    info[infoPos++] = table;

    // onto the optional stuff - check telemetry first
    if (telemLen > 0)
    {
        if (telemLen == 2)
        {
            info[infoPos++] = RADIOLIB_APRS_MIC_E_TELEMETRY_LEN_2;
        }
        else
        {
            info[infoPos++] = RADIOLIB_APRS_MIC_E_TELEMETRY_LEN_5;
        }
        for (uint8_t i = 0; i < telemLen; i++)
        {
            sprintf(&(info[infoPos]), "%02X", telem[i]);
            infoPos += 2;
        }
    }
    else
    {
        if (grid != NULL)
        {
            memcpy(&(info[infoPos]), grid, strlen(grid));
            infoPos += strlen(grid);
            info[infoPos++] = '/';
            info[infoPos++] = 'G';
        }
        if (status != NULL)
        {
            info[infoPos++] = ' ';
            memcpy(&(info[infoPos]), status, strlen(status));
            infoPos += strlen(status);
        }
        if (alt > RADIOLIB_APRS_MIC_E_ALTITUDE_UNUSED)
        {
            // altitude is offset by -10 km
            int32_t alt_val = alt + 10000;

            // ... and encoded in base 91 for some reason
            info[infoPos++] = (alt_val / 8281) + 33;
            info[infoPos++] = ((alt_val % 8281) / 91) + 33;
            info[infoPos++] = ((alt_val % 8281) % 91) + 33;
            info[infoPos++] = '}';
        }
    }
    info[infoPos++] = '\0';

    strRet = String(info);
    return strRet;
}
