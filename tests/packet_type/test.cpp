#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

#include "aprs/packet_type.h"

namespace
{
void checkBoth(const std::string &packet, uint16_t type)
{
    assert(pkgType(packet.c_str()) == type);
    assert(pkgType(packet.c_str(), packet.size()) == type);

    const std::string wrapped = "}W1AW>APRS:" + packet;
    assert(pkgType(wrapped.c_str()) == (FILTER_THIRDPARTY | type));
    assert(pkgType(wrapped.c_str(), wrapped.size()) == (FILTER_THIRDPARTY | type));
}

void checkReuse(const char *longPacket, uint16_t longType,
                const char *shortPacket, uint16_t shortType)
{
    char workspace[300]{};
    for (int i = 0; i < 3; ++i)
    {
        std::strcpy(workspace, longPacket);
        assert(pkgType(workspace) == longType);
        assert(pkgType(workspace, std::strlen(longPacket)) == longType);
        // Reuse storage, writing only the current frame and its NUL.
        std::strcpy(workspace, shortPacket);
        assert(pkgType(workspace) == shortType);
        assert(pkgType(workspace, std::strlen(shortPacket)) == shortType);
    }
}

void checkWeatherOffsets()
{
    for (char type : std::string("!=/@"))
    {
        for (size_t offset : {10u, 16u, 18u, 25u})
        {
            std::string packet(offset + 2, 'x');
            packet[0] = type;
            packet[offset + 1] = '_';
            const bool wx = offset == 16 || offset == 25 || type == '!' || type == '=';
            checkBoth(packet, FILTER_POSITION | (wx ? FILTER_WX : 0));

            // Every NUL before the candidate must hide that candidate.
            for (size_t i = 1; i <= offset + 1; ++i)
            {
                std::string binary = packet;
                binary[i] = '\0';
                checkBoth(binary, FILTER_POSITION);
            }

            packet.pop_back();
            checkBoth(packet, FILTER_POSITION);
        }
    }

    // A valid early candidate remains visible even with NUL before later ones.
    std::string packet(27, 'x');
    packet[0] = '!';
    packet[11] = packet[17] = packet[19] = packet[26] = '_';
    packet[12] = '\0';
    checkBoth(packet, FILTER_POSITION | FILTER_WX);
    packet[10] = '\0';
    checkBoth(packet, FILTER_POSITION);
}
}

int main()
{
    const uint16_t positionWx = FILTER_POSITION | FILTER_WX;
    const uint16_t objectWx = FILTER_OBJECT | FILTER_WX;

    // The long frame retains the existing offset-based WX classification.
    // A plain uncompressed position ends before the old comment's underscore.
    checkReuse("!4903.50N/07201.75W>Office_name", positionWx,
               "!4903.50N/07201.75W>", FILTER_POSITION);
    // A compressed position ends before the old uncompressed weather symbol.
    checkReuse("=4903.50N/07201.75W_c180s005g010t050", positionWx,
               "=/5L!!<*e7>7P[", FILTER_POSITION);
    checkReuse("/201208z/5L!!<*e7_7P[c180s005g010t050", positionWx,
               "!/5L!!<*e7>7P[", FILTER_POSITION);
    // A timestamped compressed position ends before the old weather symbol.
    checkReuse("@201208z4903.50N/07201.75W_c180s005g010t050", positionWx,
               "@201208z/5L!!<*e7>7P[", FILTER_POSITION);
    checkReuse(";HOME     *201208z4903.50N/07201.75W_c180s005g010t050", objectWx,
               ";HOME     *201208z/5L!!<*e7>7P[", FILTER_OBJECT);
    checkReuse(":W1AW     :PARM.RxTraffic", FILTER_TELEMETRY,
               ":W1AW     :Hi", FILTER_MESSAGE);
    checkReuse("}W1AW>APRS:!4903.50N/07201.75W>Office_name",
               FILTER_THIRDPARTY | positionWx,
               "}W1AW>APRS:!4903.50N/07201.75W>",
               FILTER_THIRDPARTY | FILTER_POSITION);

    // Complete APRS information fields and the established firmware flags.
    const struct
    {
        const char *packet;
        uint16_t type;
    } examples[] = {
        {"", 0},
        {"!4903.50N/07201.75W>", FILTER_POSITION},
        {"=4903.50N/07201.75W>", FILTER_POSITION},
        {"/201208z4903.50N/07201.75W>", FILTER_POSITION},
        {"@201208z4903.50N/07201.75W>", FILTER_POSITION},
        {"!/5L!!<*e7>7P[", FILTER_POSITION},
        {"!4903.50N/07201.75W_c180s005g010t050", positionWx},
        {"@201208z4903.50N/07201.75W_c180s005g010t050", positionWx},
        // Retain the existing r/g/t/P fallback for a complete field.
        {"!4903.50N/07201.75W>Parking report", positionWx},
        {"_12201200c180s005g010t050", FILTER_WX},
        {":W1AW     :Hi", FILTER_MESSAGE},
        {":W1AW     :ack12", FILTER_MESSAGE},
        {":W1AW     :PARM.RxTraffic", FILTER_TELEMETRY},
        {":W1AW     :UNIT.packets", FILTER_TELEMETRY},
        {":W1AW     :EQNS.0,1,0,0,1,0,0,1,0,0,1,0,0,1,0", FILTER_TELEMETRY},
        {":W1AW     :BITS.11111111,Weather", FILTER_TELEMETRY},
        {"T#001,042,000,000,000,000,00000000", FILTER_TELEMETRY},
        {"$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47",
         FILTER_POSITION},
        {"'Mic-E", FILTER_POSITION | FILTER_MICE},
        {"`Mic-E", FILTER_POSITION | FILTER_MICE},
        {">Portable station", FILTER_STATUS},
        {"{User defined", FILTER_STATUS},
        {"<Capabilities", FILTER_STATUS},
        {"?APRS?", FILTER_QUERY},
        {")HOME!4903.50N/07201.75W>", FILTER_ITEM},
        {";HOME     *201208z4903.50N/07201.75W>", FILTER_OBJECT},
        {";HOME     *201208z/5L!!<*e7>7P[", FILTER_OBJECT},
        {";HOME     *201208z4903.50N/07201.75W_c180s005g010t050", objectWx},
        {"}W1AW>APRS:>Portable station", FILTER_THIRDPARTY | FILTER_STATUS},
        {"}W1AW>APRS:T#001,042,000,000,000,000,00000000",
         FILTER_THIRDPARTY | FILTER_TELEMETRY},
        {"#Peet Bros", FILTER_WX},
        {"*Peet Bros", FILTER_WX},
        {"Invalid", 0},
    };
    for (const auto &example : examples)
        checkBoth(example.packet, example.type);

    checkWeatherOffsets();
    checkBoth("!", FILTER_POSITION);
    checkBoth(":", FILTER_MESSAGE);
    checkBoth(";", FILTER_OBJECT);
    checkBoth("}", FILTER_THIRDPARTY);
    checkBoth("!rgPt", positionWx);
    checkBoth(std::string("!rg\0Pt", 6), FILTER_POSITION);
    checkBoth(std::string("!rgPt\0rest", 10), positionWx);
    checkBoth(std::string("!rg\xffPt", 6), positionWx);
    checkBoth(std::string("\xff", 1), 0);
    checkBoth(std::string("\0!rgPt", 6), 0);
    checkBoth(std::string("}W1AW\0>APRS:!rgPt", 17), FILTER_THIRDPARTY);
    checkBoth(std::string("}W1AW>APRS:\0!rgPt", 17), FILTER_THIRDPARTY);

    for (const char *prefix : {"PARM", "UNIT", "EQNS", "BITS"})
    {
        const std::string packet = std::string(":W1AW     :") + prefix;
        checkBoth(packet, FILTER_TELEMETRY);
        checkBoth(packet.substr(0, packet.size() - 1), FILTER_MESSAGE);
        for (size_t i = 1; i < packet.size(); ++i)
        {
            std::string binary = packet;
            binary[i] = '\0';
            checkBoth(binary, FILTER_MESSAGE);
        }
    }

    std::string object(37, 'x');
    object[0] = ';';
    object[36] = '_';
    checkBoth(object, objectWx);
    for (size_t i = 1; i < object.size(); ++i)
    {
        std::string binary = object;
        binary[i] = '\0';
        checkBoth(binary, FILTER_OBJECT);
    }
    checkBoth(object.substr(0, 36), FILTER_OBJECT);

    std::string longPacket(244, 'x');
    longPacket[0] = '!';
    checkBoth(longPacket, FILTER_POSITION);
    longPacket.replace(240, 4, "rgPt");
    checkBoth(longPacket, positionWx);
    longPacket[239] = '\0';
    checkBoth(longPacket, FILTER_POSITION);

    std::puts("Packet classification and workspace reuse passed");
}
