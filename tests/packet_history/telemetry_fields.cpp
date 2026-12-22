#include <cassert>
#include <cstring>
#include <string>
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "parse_aprs.h"
#include "pbuf.h"

// Each test thread is one producer.
static thread_local fw::aprs::HistoryWorkspace workspace;

namespace
{
std::string frameLine(bool wrapped, const std::string &body)
{
    std::string line = wrapped ? "N0GW>APRS:}K1ABC-1>APRS:" : "K1ABC-1>APRS:";
    return line + body;
}

// Keep metadata storage across invocations to exercise parser reuse.
void parseFields(pbuf_t &frame, const std::string &line, bool includeNul = false,
                 const char *storageSuffix = "")
{
    const auto stored = line + storageSuffix;
    assert(stored.size() < sizeof(frame.data));
    memcpy(frame.data, stored.c_str(), stored.size() + 1);
    frame.packet_len = line.size() + includeNul;
    frame.buf_len = sizeof(frame.data);
    frame.srccall_end = strchr(frame.data, '>');
    frame.dstcall_end = frame.dstcall_end_or_ssid = strchr(frame.data, ':');
    frame.info_start = frame.dstcall_end + 1;
    ParseAPRS parser;
    assert(parser.parse_aprs(&frame));
}

TelemetryType receiveFields(const std::string &line, bool wrapped)
{
    const rfRxInfoType rf{2, -87.5, 3.25, 125};
    const int idx = pkgListUpdate(workspace, wrapped ? "N0GW" : "K1ABC-1", line.c_str(),
                                  pkgType(strchr(line.c_str(), ':') + 1), wrapped, wrapped ? nullptr : &rf);
    assert(idx >= 0);
    pkgListType record{};
    TelemetryType row{};
    char raw[300];
    assert(snapshotPacket(idx, record, raw, sizeof(raw), &row));
    assert(record.tlm >= 0 && record.channel == wrapped);
    assert(record.rfch == (wrapped ? 0 : rf.rfch));
    assert(!strcmp(raw, line.c_str()) && !strcmp(row.owner.callsign, "K1ABC-1"));
    return row;
}

void labels(pbuf_t &frame, bool wrapped, bool unit, const char *body,
            const char *const (&expected)[5], const char *const (*cached)[5] = nullptr)
{
    const auto line = frameLine(wrapped, std::string(":K1ABC-1  :") + body);
    parseFields(frame, line, wrapped);
    assert(frame.flags & (unit ? F_UNIT : F_PARM));
    const auto &values = unit ? frame.tlm_unit.val : frame.tlm_parm.val;
    for (int i = 0; i < 5; ++i)
        assert(!strcmp(values[i], expected[i]));
    assert(!memcmp(frame.data, line.c_str(), line.size() + 1));
    auto row = receiveFields(line, wrapped);
    const auto &rowValues = unit ? row.UNIT : row.PARM;
    for (int i = 0; i < 5; ++i)
        assert(!strcmp(rowValues[i], cached ? (*cached)[i] : expected[i]));
    TelemetryType overlay{};
    assert(overlayTelemetry(overlay, line.c_str(), line.size(), frame));
    const auto &overlayValues = unit ? overlay.UNIT : overlay.PARM;
    for (int i = 0; i < 5; ++i)
        assert(!strcmp(overlayValues[i], rowValues[i]));
}

void equations(pbuf_t &frame, bool wrapped, const char *body, const float (&expected)[15])
{
    const auto line = frameLine(wrapped, std::string(":K1ABC-1  :") + body);
    parseFields(frame, line, wrapped);
    assert(frame.flags & F_EQNS);
    for (int i = 0; i < 15; ++i)
        assert(frame.tlm_eqns.val[i] == expected[i]);
    assert(!memcmp(frame.data, line.c_str(), line.size() + 1));
    auto row = receiveFields(line, wrapped);
    assert(row.EQNS_FLAG);
    for (int i = 0; i < 15; ++i)
        assert(row.EQNS[i] == expected[i]);
    TelemetryType overlay{};
    assert(overlayTelemetry(overlay, line.c_str(), line.size(), frame));
    for (int i = 0; i < 15; ++i)
        assert(overlay.EQNS[i] == row.EQNS[i]);
}

float evaluate(const TelemetryType &row, int channel)
{
    const float *eqns = row.EQNS + 3 * channel;
    const float x = row.RAW[channel];
    return eqns[0] * x * x + eqns[1] * x + eqns[2];
}

void checkLabels(pbuf_t &frame, bool wrapped)
{
    labels(frame, wrapped, true, "UNIT.C,V,,kmh,dB,On,Off,Up,Dn,Hi,Lo,In,Out",
           {"C", "V", "", "kmh", "dB"});
    labels(frame, wrapped, false, "PARM.Temp,Volt,,Speed,RSSI,Dig1",
           {"Temp", "Volt", "", "Speed", "RSSI"});
    auto row = receiveFields(frameLine(wrapped, "T#123,001,002,003,004,005,10000000"), wrapped);
    assert(row.ch_mask == 31 && row.VAL[2] == 3 && row.RAW[2] == 3);
    assert(!row.PARM[2][0] && !row.UNIT[2][0]);
    assert(!strcmp(row.PARM[3], "Speed") && !strcmp(row.UNIT[3], "kmh"));
    assert(!strcmp(row.PARM[4], "RSSI") && !strcmp(row.UNIT[4], "dB"));

    labels(frame, wrapped, false, "PARM.,Volt,Count,Speed,RSSI,Dig1,Dig2,Dig3,Dig4,Dig5,Dig6,Dig7,Dig8",
           {"", "Volt", "Count", "Speed", "RSSI"});
    labels(frame, wrapped, false, "PARM.Temp,Volt,Count,Speed,,Dig1",
           {"Temp", "Volt", "Count", "Speed", ""});
    labels(frame, wrapped, true, "UNIT.C,V,ct,kmh,,On",
           {"C", "V", "ct", "kmh", ""});
    labels(frame, wrapped, false, "PARM.,,,,,Dig1,,Dig3", {"", "", "", "", ""});
    labels(frame, wrapped, true, "UNIT.,,,,,On,,Up", {"", "", "", "", ""});
    labels(frame, wrapped, false, "PARM.Temp,Volt,Count,Speed, \r\n",
           {"Temp", "Volt", "Count", "Speed", ""});
    labels(frame, wrapped, true, "UNIT.C,V,ct,kmh, \r\n", {"C", "V", "ct", "kmh", ""});
    labels(frame, wrapped, false, "PARM.Air T,Wind S,A B, C,Last \r\n",
           {"Air T", "Wind S", "A B", " C", "Last"});
    labels(frame, wrapped, true, "UNIT.m s,k W,A h, K,dB \r\n", {"m s", "k W", "A h", " K", "dB"});
    const char *const shortNames[5] = {"RX", "TX", "DROP", "LongNa", "Temp"};
    labels(frame, wrapped, false, "PARM.RxTraffic,TxTraffic,RxDrop,LongName,Temp",
           {"RxTraffic", "TxTraffic", "RxDrop", "LongName", "Temp"}, &shortNames);
    labels(frame, wrapped, false, "PARM.Temp", {"Temp", "", "", "", ""});
    const char *const shortUnits[5] = {"mV", "km", "Vol", "ct", "dB"};
    labels(frame, wrapped, true, "UNIT.mV/s,km/h,Volt,ct,dB",
           {"mV/s", "km/h", "Volt", "ct", "dB"}, &shortUnits);
    labels(frame, wrapped, true, "UNIT.,mV", {"", "mV", "", "", ""});
    labels(frame, wrapped, true, "UNIT.", {"", "", "", "", ""});
    labels(frame, wrapped, false, "PARM.Air ,Wind S", {"Air ", "Wind S", "", "", ""});
}

void checkEquations(pbuf_t &frame, bool wrapped)
{
    equations(frame, wrapped, "EQNS.,2,1,0,3,4,0,1,0,0,1,0,0,1,0",
              {0,2,1,0,3,4,0,1,0,0,1,0,0,1,0});
    equations(frame, wrapped, "EQNS.0,2,,0,3,4,0,1,0,0,1,0,0,1,0",
              {0,2,0,0,3,4,0,1,0,0,1,0,0,1,0});
    equations(frame, wrapped, "EQNS.0,2,1,0,3,,0,1,0", {0,2,1,0,3,0,0,1,0});
    equations(frame, wrapped, "EQNS.0,2,1,0,3,4,0,1,0,0,1,0,0,1, \r\n",
              {0,2,1,0,3,4,0,1,0,0,1,0,0,1,0});
    equations(frame, wrapped, "EQNS.,,1,,,4,0,1,0", {0,0,1,0,0,4,0,1,0});
    equations(frame, wrapped, "EQNS.1,2,3,4,5,6,7,8,9,10,11,12,13,14,15",
              {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15});
    equations(frame, wrapped, "EQNS.0,2,1,0,3,4", {0,2,1,0,3,4});
    const auto line = frameLine(wrapped, "T#001,005,005,005,005,005,00000000");
    auto row = receiveFields(line, wrapped);
    parseFields(frame, line);
    assert(overlayTelemetry(row, line.c_str(), line.size(), frame));
    assert(evaluate(row, 0) == 11 && evaluate(row, 1) == 19);
    equations(frame, wrapped, "EQNS.0,2,1", {0,2,1});
    equations(frame, wrapped, "EQNS.-0.125,+2.5e-3,  3.25 \r\n",
              {-0.125f,0.0025f,3.25f});
    equations(frame, wrapped, "EQNS.", {});
}

void checkLegacy(pbuf_t &frame, bool wrapped)
{
    // Actual legacy wire values from posmeta5-pairs1b.out; corrected values
    // from roles1-sparse2.out. Both have two active position sensors.
    labels(frame, wrapped, false, "PARM.,A2,A4,,,,,,,,,,, \r\n", {"A2", "A4", "", "", ""});
    labels(frame, wrapped, true, "UNIT.,,mV,,,,,,,,,,, \r\n", {"", "mV", "", "", ""});
    equations(frame, wrapped, "EQNS.,0.375,1.375,2.375,0.625,1.625,2.625,0,1,0,0,1,0,0,1,0 \r\n",
              {0.375,1.375,2.375,0.625,1.625,2.625,0,1,0,0,1,0,0,1,0});
    const auto line = frameLine(wrapped, "!4903.50N/07201.75W>|!\"\"A&\"|");
    auto row = receiveFields(line, wrapped);
    assert(row.seq == 1 && row.ch_mask == 3 && row.RAW[0] == 123 && row.RAW[1] == 456);
    assert(evaluate(row, 0) == 5844.875f && evaluate(row, 1) == 130703.625f);
    labels(frame, wrapped, false, "PARM.A2,A4,,,,,,,,,,, ", {"A2", "A4", "", "", ""});
    labels(frame, wrapped, true, "UNIT.,mV,,,,,,,,,,, ", {"", "mV", "", "", ""});
    equations(frame, wrapped, "EQNS.0.375,1.375,2.375,0.625,1.625,2.625,0,1,0,0,1,0,0,1,0 ",
              {0.375,1.375,2.375,0.625,1.625,2.625,0,1,0,0,1,0,0,1,0});
    row = receiveFields(line, wrapped);
    assert(evaluate(row, 0) == 5844.875f && evaluate(row, 1) == 130703.625f);

    // An extra field without the legacy padding is insufficient evidence
    // to shift valid analog positions. Preserve the leading empty field.
    labels(frame, wrapped, false, "PARM.,Volt,Count,Speed,RSSI,D1,D2,D3,D4,D5,D6,D7,D8,D9",
           {"", "Volt", "Count", "Speed", "RSSI"});
    labels(frame, wrapped, true, "UNIT.,V,ct,kmh,dB,D1,D2,D3,D4,D5,D6,D7,D8,D9",
           {"", "V", "ct", "kmh", "dB"});
    equations(frame, wrapped, "EQNS.,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15",
              {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14});
}

void checkDefinitionText(pbuf_t &frame, bool wrapped, const char *body,
                         uint16_t flags, const char *addressee = "K1ABC-1  ")
{
    const auto line = frameLine(wrapped, std::string(":") + addressee + ':' + body);
    parseFields(frame, line, wrapped);
    assert(frame.flags == flags);
    assert((frame.packettype & T_TELEMETRY) && !(frame.packettype & T_MESSAGE));
    assert(!memcmp(frame.data, line.c_str(), line.size() + 1));
    assert(frame.dstname == frame.info_start + 1);
    assert(frame.dstname_len == static_cast<int>(strcspn(addressee, " ")));
    assert(!memcmp(frame.dstname, addressee, 9));
    assert(frame.comment == frame.info_start + 1);
    assert(frame.comment_len == strlen(addressee) + 1 + strlen(body));
    assert(!memcmp(frame.comment, line.c_str() + (frame.comment - frame.data), frame.comment_len));
    assert(!frame.msg.body && !frame.msg.body_len && !frame.msg.msgid && !frame.msg.msgid_len);
}

void checkLiteralDefinitions(pbuf_t &frame, bool wrapped)
{
    // These labels and bit titles are ordinary definition text, even when
    // they resemble optional position/comment data.
    receiveFields(frameLine(wrapped, "T#123,005,002,003,004,005,10000000"), wrapped);
    const char *markers[] = {"RNG", "PHG", "|ss11|", "RNG0050"};
    for (const char *marker : markers)
    {
        const auto body = std::string("PARM.Temp,") + marker + ",Volt,Speed,RSSI";
        checkDefinitionText(frame, wrapped, body.c_str(), F_PARM);
        assert(!strcmp(frame.tlm_parm.val[1], marker) && !strcmp(frame.tlm_parm.val[2], "Volt"));
        const auto line = frameLine(wrapped, ":K1ABC-1  :" + body);
        auto row = receiveFields(line, wrapped);
        assert(row.seq == 123 && row.RAW[0] == 5 && row.BITS == 128 && row.bits_valid);
        assert(!strcmp(row.PARM[2], "Volt"));
        assert(overlayTelemetry(row, line.c_str(), line.size(), frame));
        assert(row.seq == 123 && row.RAW[0] == 5 && row.BITS == 128 && row.bits_valid);
    }
    checkDefinitionText(frame, wrapped, "UNIT.C,RNG,PHG,/A=001234,dB", F_UNIT);
    assert(!strcmp(frame.tlm_unit.val[2], "PHG") && !strcmp(frame.tlm_unit.val[3], "/A=001234"));
    checkDefinitionText(frame, wrapped, "EQNS.0,2,1", F_EQNS, "N0RNG-1  ");
    assert(frame.tlm_eqns.val[0] == 0 && frame.tlm_eqns.val[1] == 2 && frame.tlm_eqns.val[2] == 1);
    checkDefinitionText(frame, wrapped, "BITS.10000000,RNG0050 PHG1234 |ss11| /A=001234", F_BITS);
    assert(frame.telemetry.bitsFlag == 128);
}

void checkShortDefinitionPrefix(pbuf_t &frame, bool wrapped)
{
    for (const char *keyword : {"PARM", "UNIT", "EQNS", "BITS"})
    {
        const auto line = frameLine(wrapped, std::string(":K1ABC-1  :") + keyword);
        // A longer packet in the storage can leave a complete telemetry
        // definition prefix just beyond the declared end of this message.
        parseFields(frame, line, false, ".1,2,3,4,5");
        assert((frame.packettype & T_MESSAGE) && !(frame.packettype & T_TELEMETRY));
        assert(!(frame.flags & (F_PARM | F_UNIT | F_EQNS | F_BITS)));
        assert(!strcmp(frame.data, (line + ".1,2,3,4,5").c_str()));
    }
}

void checkBodyEnd(pbuf_t &frame, bool wrapped)
{
    // The caller's packet length determines the end, including when the
    // reusable storage still contains bytes from a longer packet.
    auto line = frameLine(wrapped, ":K1ABC-1  :PARM.Air T");
    parseFields(frame, line, false, ",Speed,RSSI");
    assert(!strcmp(frame.tlm_parm.val[0], "Air T") && !frame.tlm_parm.val[1][0]);
    assert(!strcmp(frame.data, (line + ",Speed,RSSI").c_str()));
    line = frameLine(wrapped, ":K1ABC-1  :UNIT.m");
    parseFields(frame, line, false, "V,kmh");
    assert(!strcmp(frame.tlm_unit.val[0], "m") && !frame.tlm_unit.val[1][0]);
    assert(!strcmp(frame.data, (line + "V,kmh").c_str()));
    line = frameLine(wrapped, ":K1ABC-1  :EQNS.0,2,1");
    parseFields(frame, line, false, "5,0,3,4");
    assert(frame.tlm_eqns.val[0] == 0 && frame.tlm_eqns.val[1] == 2 && frame.tlm_eqns.val[2] == 1);
    for (int i = 3; i < 15; ++i)
        assert(frame.tlm_eqns.val[i] == 0);
    assert(!strcmp(frame.data, (line + "5,0,3,4").c_str()));
}
} // namespace

void testTelemetryMetadataFields()
{
    for (bool wrapped : {false, true})
    {
        pbuf_t frame{};
        checkLabels(frame, wrapped);
        checkEquations(frame, wrapped);
        checkLegacy(frame, wrapped);
        checkBodyEnd(frame, wrapped);
        checkLiteralDefinitions(frame, wrapped);
        checkShortDefinitionPrefix(frame, wrapped);
    }
}
