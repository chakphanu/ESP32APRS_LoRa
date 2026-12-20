#include "reports.h"
#include "config.h"
#include "aprs/path.h"
#include "aprs/tx.h"

void tracker_status(char *text)
{
    char name[50];
    memset(name, 0, 50);
    if (config.trk_ssid > 0)
        sprintf(name, "%s-%d>APE32L", config.trk_mycall, config.trk_ssid);
    else
        sprintf(name, "%s>APE32L", config.trk_mycall);

    String tnc2Raw = String(name);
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
    tnc2Raw += ":>";
    tnc2Raw += String(text);

    uint8_t SendMode = 0;
    if (config.trk_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.trk_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.trk_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(tnc2Raw.c_str(), tnc2Raw.length(), 0, SendMode);
}

void igate_status(char *text)
{
    char name[50];
    memset(name, 0, 50);
    if (config.igate_ssid > 0)
        sprintf(name, "%s-%d>APE32L", config.igate_mycall, config.igate_ssid);
    else
        sprintf(name, "%s>APE32L", config.igate_mycall);

    String tnc2Raw = String(name);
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
    tnc2Raw += ":>";
    tnc2Raw += String(text);

    uint8_t SendMode = 0;
    if (config.igate_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.igate_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.igate_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(tnc2Raw.c_str(), tnc2Raw.length(), 0, SendMode);
}

void digi_status(char *text)
{
    char name[50];
    memset(name, 0, 50);
    if (config.digi_ssid > 0)
        sprintf(name, "%s-%d>APE32L", config.digi_mycall, config.digi_ssid);
    else
        sprintf(name, "%s>APE32L", config.digi_mycall);

    String tnc2Raw = String(name);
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
    tnc2Raw += ":>";
    tnc2Raw += String(text);

    uint8_t SendMode = 0;
    if (config.digi_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.digi_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.digi_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(tnc2Raw.c_str(), tnc2Raw.length(), 0, SendMode);
}
