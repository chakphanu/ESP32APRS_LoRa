#include "main.h"
#include "link.h"

using fw::network::aprsClient;

String sendIsAckMsg(String toCallSign, int msgId)
{
    char str[250];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    snprintf(call, sizeof(call), "%s-%d", config.igate_mycall, config.igate_ssid);
    // APRS addressee field is 9 characters, never copy an unbounded callsign
    strlcpy(&call[0], toCallSign.c_str(), 10);
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;
    memset(&str[0], 0, 250);

    snprintf(str, sizeof(str), "%s-%d>APE32L%s::%s:ack%d", config.igate_mycall, config.igate_ssid, VERSION, call, msgId);
    //	client.println(str);
    return String(str);
}

void sendIsPkg(char *raw)
{
    char str[300];
    snprintf(str, sizeof(str), "%s-%d>APE32L%s:%s", config.igate_mycall, config.igate_ssid, VERSION, raw);
    // client.println(str);
    aprsClient.writeLine(str);
    if (config.digi_en)
        pkgTxPush(str, strlen(str), 0, RF_CHANNEL);
}

void sendIsPkgMsg(char *raw)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    if (config.igate_ssid == 0)
        snprintf(call, sizeof(call), "%s", config.igate_mycall);
    else
        snprintf(call, sizeof(call), "%s-%d", config.igate_mycall, config.igate_ssid);
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (config.igate_ssid == 0)
        snprintf(str, sizeof(str), "%s>APE32L::%s:%s", config.igate_mycall, call, raw);
    else
        snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s", config.igate_mycall, config.igate_ssid, call, raw);

    aprsClient.writeLine(str);
    // if (config.tnc && config.tnc_digi)
    //     pkgTxUpdate(str, 0);
    // APRS_sendTNC2Pkt(tnc2Raw); // Send packet to RF
}
