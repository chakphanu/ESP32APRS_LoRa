#include "reports.h"
#include "weather.h"
#include "config.h"
#include "config_persistence.h"
#include "aprs/position.h"
#include "aprs/path.h"
#include "gnss/quality.h"

String wx_report(double lat, double lon, double alt, String comment)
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
    // char strAltitude[12];
    // memset(strAltitude, 0, sizeof(strAltitude));
    // if (alt > 0)
    // {
    //     sprintf(strAltitude, "/A=%06d", (int)(alt * 3.28F));
    // }
    if (config.wx_gps)
    {
        const auto quality = fw::gnss::fixQuality();
        if (quality.satellites > 5 && quality.hdop() < 5)
            mslAltitude = alt;
    }
    else
    {
        mslAltitude = alt;
    }
    char object[10];
    bool objectReport;
    bool timestamp;
    {
        fw::settings::Edit edit;
        const size_t objectLength = strnlen(config.wx_object, sizeof(config.wx_object));
        objectReport = objectLength >= 3;
        if (objectReport)
        {
            memset(object, 0x20, sizeof(object));
            const size_t capacity = sizeof(object) - 1;
            memcpy(object, config.wx_object, objectLength < capacity ? objectLength : capacity);
            object[capacity] = 0;
            if (edit)
                config.wx_timestamp = true; // Force timestamp for wx object reports.
        }
        timestamp = config.wx_timestamp;
    }

    if (objectReport)
    {
        String timeStamp = getTimeStamp();
        sprintf(loc, ";%s*%s%02d%02d.%02d%c/%03d%02d.%02d%c_", object, timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, lon_dd, lon_mm, lon_ss, lon_ew);
    }
    else
    {
        if (timestamp)
        {
            String timeStamp = getTimeStamp();
            sprintf(loc, "@%s%02d%02d.%02d%c/%03d%02d.%02d%c_", timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, lon_dd, lon_mm, lon_ss, lon_ew);
        }
        else
        {
            sprintf(loc, "!%02d%02d.%02d%c/%03d%02d.%02d%c_", lat_dd, lat_mm, lat_ss, lat_ns, lon_dd, lon_mm, lon_ss, lon_ew);
        }
    }
    char *strtmp = (char *)calloc(500, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 500);
        if (config.wx_ssid == 0)
            sprintf(strtmp, "%s>APE32L", config.wx_mycall);
        else
            sprintf(strtmp, "%s-%d>APE32L", config.wx_mycall, config.wx_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }

    if (config.wx_path < 5)
    {
        if (config.wx_path > 0)
            tnc2Raw += "-" + String(config.wx_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.wx_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(loc);
    char WxRaw[500];
    if (!getRawWx(WxRaw, sizeof(WxRaw)))
        return String();
    tnc2Raw += String(WxRaw);
    tnc2Raw += comment + String(config.wx_comment);
    return tnc2Raw;
}
