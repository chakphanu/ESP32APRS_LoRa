#include "reports.h"
#include "main.h"
#include "aprs/beacon.h"
#include "aprs/position.h"
#include "aprs/path.h"
#include <parse_aprs.h>

String getTimeStamp()
{
    char strtmp[50];
    time_t now;
    time(&now);
    struct tm *info = gmtime(&now);
    sprintf(strtmp, "%02d%02d%02dz", info->tm_mday, info->tm_hour, info->tm_min);
    return String(strtmp);
}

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

// motionKnown false leaves the course/speed form blank: a space in the c
// column means the cs bytes carry no course or speed (APRS101 ch. 9).
String compress_position(double nowLat, double nowLng, int alt_feed, double course, uint16_t spdKnot, bool motionKnown, char table, char symbol, bool gps)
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
            if (!config.rf.power)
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
        aprs_position[9] = motionKnown ? (char)('!' + c) : ' ';
        aprs_position[10] = motionKnown ? (char)('!' + s) : ' ';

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

String trk_gps_postion(const fw::position::PositionData &fix, String comment)
{
    String rawData = "";
    String lat, lon;
    double nowLat, nowLng;
    char rawTNC[300];
    char aprs_table, aprs_symbol;
    // char timestamp[10];
    struct tm tmstruct;
    double dist, course, speed;
    time_t nowTime;

    memset(rawTNC, 0, sizeof(rawTNC));
    // getLocalTime(&tmstruct, 5000);
    // sprintf(timestamp, "%02d%02d%02d%02d", (tmstruct.tm_mon + 1), tmstruct.tm_mday, tmstruct.tm_hour, tmstruct.tm_min);
    time(&nowTime);
    if (lastTimeStamp == 0)
        lastTimeStamp = nowTime;

    // lastTimeStamp=10000;
    // nowTime=lastTimeStamp+1800;
    time_t tdiff = nowTime - lastTimeStamp;

    // aprs_table = config.aprs_table;
    // aprs_symbol = config.aprs_symbol;
    if (config.trk_smartbeacon)
    {
        if (SB_SPEED < config.trk_lspeed)
        {
            aprs_table = config.trk_symstop[0];
            aprs_symbol = config.trk_symstop[1];
            SB_SPEED = 0;
        }
        else
        {
            aprs_table = config.trk_symmove[0];
            aprs_symbol = config.trk_symmove[1];
        }
    }
    else
    {
        aprs_table = config.trk_symbol[0];
        aprs_symbol = config.trk_symbol[1];
    }

    if (fix.valid)
    {
        nowLat = fix.latitude;
        nowLng = fix.longitude;

        uint16_t spdKnot;
        bool motionKnown = true;
        if ((LastLng == 0 || LastLat == 0) && !fix.motionValid)
        {
            // No speed/course reading and no previous point to derive one:
            // Mic-E sends course 0 (unknown) and speed 0, the compressed
            // form leaves its cs bytes blank.
            course = 0;
            spdKnot = 0;
            motionKnown = false;
        }
        else if (LastLng == 0 || LastLat == 0)
        {
            course = fix.courseDeg;
            spdKnot = (uint16_t)fix.speedKnots();
        }
        else
        {
            dist = aprsParse.distance(LastLng, LastLat, nowLng, nowLat);
            course = aprsParse.direction(LastLng, LastLat, nowLng, nowLat);
            if (dist > 50.0F)
                dist = 0;
            if (tdiff > 10 && (nowTime > lastTimeStamp))
                speed = dist / ((double)tdiff / 3600);
            else
                speed = 0.0F;

            if (speed > 999)
                speed = 999.0F;
            // uint16_t spdMph=(uint16_t)(speed / 1.609344);
            spdKnot = (uint16_t)(speed * 0.53996F);
            if (spdKnot > 94)
                spdKnot = 0;
        }

        LastLat = nowLat;
        LastLng = nowLng;
        lastTimeStamp = nowTime;

        if (config.trk_compress)
        { // Compress DATA

            //  ESP_LOGE("GPS", "Compress=%s", aprs_position);
            if ((strlen(config.trk_item) >= 3) || (config.trk_timestamp) || (config.trk_mice_type == 8))
            {
                // The GNSS fix type needs a current GGA reading; placeholder
                // or aged satellites never count.
                const bool gpsFix = fix.qualityValid && fix.quality.satellites > 3;
                String compPosition = compress_position(nowLat, nowLng, fix.altitudeFeet(), course, spdKnot, motionKnown, aprs_table, aprs_symbol, gpsFix);
                char object[10];
                memset(object, 0x20, 10);
                memcpy(object, config.trk_item, strlen(config.trk_item));
                object[9] = 0;
                if (config.trk_timestamp)
                {
                    String timeStamp = getTimeStamp();
                    sprintf(rawTNC, ";%s*%s%s", object, timeStamp.c_str(), compPosition.c_str());
                }
                else if(strlen(config.trk_item) >= 3)
                {
                    sprintf(rawTNC, ")%s!%s", config.trk_item, compPosition.c_str());
                }else
                {
                    sprintf(rawTNC, "!%s", compPosition.c_str());
                }
            }
            else
            {
                char destCallsign[8];
                String compPosition = compressMicE(destCallsign, nowLat, nowLng, (uint16_t)course, spdKnot, config.trk_mice_type, NULL, 0, NULL, NULL, (int32_t)fix.altitudeM(), aprs_table, aprs_symbol);
                String tnc2Raw = "";
                char *strtmp = (char *)calloc(300, sizeof(char));
                if (strtmp)
                {
                    memset(strtmp, 0, 300);
                    if (config.trk_ssid == 0)
                        sprintf(strtmp, "%s>%s", config.trk_mycall, destCallsign);
                    else
                        sprintf(strtmp, "%s-%d>%s", config.trk_mycall, config.trk_ssid, destCallsign);
                    tnc2Raw = String(strtmp);
                    free(strtmp);
                }
                if (config.trk_path < 5)
                {
                    if (config.trk_path > 0)
                        tnc2Raw += "-" + String(config.trk_path);
                }
                else
                {
                    tnc2Raw += ",";
                    tnc2Raw += getPath(config.trk_path);
                }
                tnc2Raw += ":";
                tnc2Raw += String(compPosition);
                tnc2Raw += comment + String(config.trk_comment);
                return tnc2Raw;
            }
        }
        else
        { // None compress DATA
            int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;
            char lon_ew = 'E';
            char lat_ns = 'N';
            if (nowLat < 0)
                lat_ns = 'S';
            if (nowLng < 0)
                lon_ew = 'W';
            DD_DDDDDtoDDMMSS(nowLat, &lat_dd, &lat_mm, &lat_ss);
            DD_DDDDDtoDDMMSS(nowLng, &lon_dd, &lon_mm, &lon_ss);
            char csd_spd[8];
            memset(csd_spd, 0, sizeof(csd_spd));
            // Without a speed/course reading the CSE/SPD extension is omitted.
            if (fix.motionValid)
                sprintf(csd_spd, "%03d/%03d", (int)fix.courseDeg, (int)fix.speedKnots());
            if (strlen(config.trk_item) >= 3)
            {
                char object[10];
                memset(object, 0x20, 10);
                memcpy(object, config.trk_item, strlen(config.trk_item));
                object[9] = 0;
                if (config.trk_timestamp)
                {
                    String timeStamp = getTimeStamp();
                    sprintf(rawTNC, ";%s*%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c%s", object, timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, aprs_table, lon_dd, lon_mm, lon_ss, lon_ew, aprs_symbol, csd_spd);
                }
                else
                {
                    sprintf(rawTNC, ")%s!%02d%02d.%02d%c%c%03d%02d.%02d%c%c%s", config.trk_item, lat_dd, lat_mm, lat_ss, lat_ns, aprs_table, lon_dd, lon_mm, lon_ss, lon_ew, aprs_symbol, csd_spd);
                }
            }
            else
            {
                if (config.trk_timestamp)
                {
                    String timeStamp = getTimeStamp();
                    sprintf(rawTNC, "/%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c%s", timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, aprs_table, lon_dd, lon_mm, lon_ss, lon_ew, aprs_symbol, csd_spd);
                }
                else
                {
                    sprintf(rawTNC, "!%02d%02d.%02d%c%c%03d%02d.%02d%c%c%s", lat_dd, lat_mm, lat_ss, lat_ns, aprs_table, lon_dd, lon_mm, lon_ss, lon_ew, aprs_symbol, csd_spd);
                }
            }
            if (config.trk_altitude)
            {

                if (fix.altitudeValid)
                {
                    char strAltitude[10];
                    memset(strAltitude, 0, sizeof(strAltitude));
                    sprintf(strAltitude, "/A=%06d", (int)fix.altitudeFeet());
                    strcat(rawTNC, strAltitude);
                }
            }
        }
    }
    else
    {
        sprintf(rawTNC, ">%s ", config.trk_item);
    }

    String tnc2Raw = "";
    char *strtmp = (char *)calloc(300, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 300);
        if (config.trk_ssid == 0)
            sprintf(strtmp, "%s>APE32A", config.trk_mycall);
        else
            sprintf(strtmp, "%s-%d>APE32A", config.trk_mycall, config.trk_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }
    if (config.trk_path < 5)
    {
        if (config.trk_path > 0)
            tnc2Raw += "-" + String(config.trk_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.trk_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(rawTNC);
    tnc2Raw += comment + String(config.trk_comment);
    return tnc2Raw;
}

String trk_fix_position(const fw::position::PositionData &gnss, String comment)
{
    char loc[100];
    String tnc2Raw = "";
    memset(loc, 0, sizeof(loc));
    if (config.trk_compress)
    { // Compress DATA

        //String compPosition = compress_position(config.trk_lat, config.trk_lon, (int)(config.trk_alt * 3.28F), 0, 0, config.trk_symbol[0], config.trk_symbol[1], true);
        // ESP_LOGE("GPS", "Compress=%s", aprs_position);
        if ((strlen(config.trk_item) >= 3) || (config.trk_timestamp) || (config.trk_mice_type == 8))
            {
                String compPosition = compress_position(config.trk_lat, config.trk_lon, (int)(config.trk_alt * 3.28F), 0, 0, true, config.trk_symbol[0], config.trk_symbol[1], true);
                char object[10];
                memset(object, 0x20, 10);
                memcpy(object, config.trk_item, strlen(config.trk_item));
                object[9] = 0;
                if (config.trk_timestamp)
                {
                    String timeStamp = getTimeStamp();
                    sprintf(loc, ";%s*%s%s", object, timeStamp.c_str(), compPosition.c_str());
                }
                else if(strlen(config.trk_item) >= 3)
                {
                    sprintf(loc, ")%s!%s", config.trk_item, compPosition.c_str());
                }else
                {
                    sprintf(loc, "!%s", compPosition.c_str());
                }
            }
            else
            {
                char destCallsign[8];
                String compPosition = compressMicE(destCallsign, config.trk_lat, config.trk_lon, 0, 0, config.trk_mice_type, NULL, 0, NULL, NULL, (int32_t)gnss.altitudeM(), config.trk_symbol[0], config.trk_symbol[1]);
                String tnc2Raw = "";
                char *strtmp = (char *)calloc(300, sizeof(char));
                if (strtmp)
                {
                    memset(strtmp, 0, 300);
                    if (config.trk_ssid == 0)
                        sprintf(strtmp, "%s>%s", config.trk_mycall, destCallsign);
                    else
                        sprintf(strtmp, "%s-%d>%s", config.trk_mycall, config.trk_ssid, destCallsign);
                    tnc2Raw = String(strtmp);
                    free(strtmp);
                }
                if (config.trk_path < 5)
                {
                    if (config.trk_path > 0)
                        tnc2Raw += "-" + String(config.trk_path);
                }
                else
                {
                    tnc2Raw += ",";
                    tnc2Raw += getPath(config.trk_path);
                }
                tnc2Raw += ":";
                tnc2Raw += String(compPosition);
                tnc2Raw += comment + String(config.trk_comment);
                return tnc2Raw;
            }
    }
    else
    {
        int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;

        char lon_ew = 'E';
        char lat_ns = 'N';
        if (config.trk_lat < 0)
            lat_ns = 'S';
        if (config.trk_lon < 0)
            lon_ew = 'W';

        DD_DDDDDtoDDMMSS(config.trk_lat, &lat_dd, &lat_mm, &lat_ss);
        DD_DDDDDtoDDMMSS(config.trk_lon, &lon_dd, &lon_mm, &lon_ss);

        if (strlen(config.trk_item) >= 3)
        {
            char object[10];
            memset(object, 0x20, 10);
            memcpy(object, config.trk_item, strlen(config.trk_item));
            object[9] = 0;
            if (config.trk_timestamp)
            {
                String timeStamp = getTimeStamp();
                sprintf(loc, ";%s*%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", object, timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, config.trk_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.trk_symbol[1]);
            }
            else
            {
                sprintf(loc, ")%s!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", config.trk_item, lat_dd, lat_mm, lat_ss, lat_ns, config.trk_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.trk_symbol[1]);
            }
        }
        else
        {
            if (config.trk_timestamp)
            {
                String timeStamp = getTimeStamp();
                sprintf(loc, "/%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, config.trk_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.trk_symbol[1]);
            }
            else
            {
                sprintf(loc, "!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", lat_dd, lat_mm, lat_ss, lat_ns, config.trk_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.trk_symbol[1]);
            }
        }

        if (config.trk_alt > 0)
        {
            char strAltitude[12];
            memset(strAltitude, 0, sizeof(strAltitude));
            sprintf(strAltitude, "/A=%06d", (int)(config.trk_alt * 3.28F));
            strcat(loc, strAltitude);
        }
    }

    char *strtmp = (char *)calloc(300, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 300);
        if (config.trk_ssid == 0)
            snprintf(strtmp, 300, "%s>APE32A", config.trk_mycall);
        else
            snprintf(strtmp, 300, "%s-%d>APE32A", config.trk_mycall, config.trk_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }
    if (config.trk_path < 5)
    {
        if (config.trk_path > 0)
            tnc2Raw += "-" + String(config.trk_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.trk_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(loc);
    tnc2Raw += comment + String(config.trk_comment);
    return tnc2Raw;
}

String igate_position(double lat, double lon, double alt, String comment)
{
    String tnc2Raw = "";
    int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;
    char loc[100];
    char lon_ew = 'E';
    char lat_ns = 'N';
    if (lat < 0)
        lat_ns = 'S';
    if (lon < 0)
        lon_ew = 'W';
    memset(loc, 0, sizeof(loc));
    DD_DDDDDtoDDMMSS(lat, &lat_dd, &lat_mm, &lat_ss);
    DD_DDDDDtoDDMMSS(lon, &lon_dd, &lon_mm, &lon_ss);
    char strAltitude[12];
    memset(strAltitude, 0, sizeof(strAltitude));
    if (alt > 0)
    {
        sprintf(strAltitude, "/A=%06d", (int)(alt * 3.28F));
    }
    if (strlen(config.igate_object) >= 3)
    {
        char object[10];
        memset(object, 0x20, 10);
        memcpy(object, config.igate_object, strlen(config.igate_object));
        object[9] = 0;
        if (config.igate_timestamp)
        {
            String timeStamp = getTimeStamp();
            sprintf(loc, ";%s*%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", object, timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, config.igate_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.igate_symbol[1]);
        }
        else
        {
            sprintf(loc, ")%s!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", config.igate_object, lat_dd, lat_mm, lat_ss, lat_ns, config.igate_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.igate_symbol[1]);
        }
    }
    else
    {
        if (config.igate_timestamp)
        {
            String timeStamp = getTimeStamp();
            sprintf(loc, "/%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, config.igate_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.igate_symbol[1]);
        }
        else
        {
            sprintf(loc, "!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", lat_dd, lat_mm, lat_ss, lat_ns, config.igate_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.igate_symbol[1]);
        }
    }
    char *strtmp = (char *)calloc(300, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 300);
        if (config.igate_ssid == 0)
            sprintf(strtmp, "%s>APE32L", config.igate_mycall);
        else
            sprintf(strtmp, "%s-%d>APE32L", config.igate_mycall, config.igate_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }
    if (config.igate_path < 5)
    {
        if (config.igate_path > 0)
            tnc2Raw += "-" + String(config.igate_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.igate_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(loc);
    tnc2Raw += String(config.igate_phg) + String(strAltitude);
    return tnc2Raw;
}

String digi_position(double lat, double lon, double alt, String comment)
{
    String tnc2Raw = "";
    int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;
    char loc[100];
    char lon_ew = 'E';
    char lat_ns = 'N';
    if (lat < 0)
        lat_ns = 'S';
    if (lon < 0)
        lon_ew = 'W';
    memset(loc, 0, sizeof(loc));
    DD_DDDDDtoDDMMSS(lat, &lat_dd, &lat_mm, &lat_ss);
    DD_DDDDDtoDDMMSS(lon, &lon_dd, &lon_mm, &lon_ss);
    char strAltitude[12];
    memset(strAltitude, 0, sizeof(strAltitude));
    if (alt > 0)
    {
        sprintf(strAltitude, "/A=%06d", (int)(alt * 3.28F));
    }
    if (config.digi_timestamp)
    {
        String timeStamp = getTimeStamp();
        sprintf(loc, "/%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, config.digi_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.digi_symbol[1]);
    }
    else
    {
        sprintf(loc, "!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", lat_dd, lat_mm, lat_ss, lat_ns, config.digi_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.digi_symbol[1]);
    }
    char *strtmp = (char *)calloc(300, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 300);
        if (config.digi_ssid == 0)
            sprintf(strtmp, "%s>APE32L", config.digi_mycall);
        else
            sprintf(strtmp, "%s-%d>APE32L", config.digi_mycall, config.digi_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }
    if (config.digi_path < 5)
    {
        if (config.digi_path > 0)
            tnc2Raw += "-" + String(config.digi_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.digi_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(loc);
    tnc2Raw += String(config.digi_phg) + String(strAltitude);
    return tnc2Raw;
}
