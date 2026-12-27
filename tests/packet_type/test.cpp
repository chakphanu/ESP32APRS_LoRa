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

void checkWeatherSymbol(const std::string &packet, uint16_t type)
{
    // Classification only needs the position through its symbol, even when
    // the rest of a compressed position or its weather fields are missing.
    checkBoth(packet, type | FILTER_WX);
    for (size_t i = 1; i < packet.size(); ++i)
    {
        std::string binary = packet;
        binary[i] = '\0';
        checkBoth(binary, type);
        checkBoth(packet.substr(0, i), type);
    }
    checkBoth(packet + std::string("\0Hello_", 7), type | FILTER_WX);
}

void checkWeatherOffsets()
{
    for (const std::string prefix : {"!", "=", "/092345z", "@092345z",
                                      ";HOME     *201208z", ";HOME     _201208z"})
    {
        const uint16_t type = prefix[0] == ';' ? FILTER_OBJECT : FILTER_POSITION;
        const char *weatherTail = "g005t077h50b09900wRSW";
        for (char table : std::string("/\\ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghij"))
        {
            const std::string compressed = table + std::string("5L!!<*e7");
            checkWeatherSymbol(prefix + compressed + "_", type);
            checkBoth(prefix + compressed + "_7P[" + weatherTail, type | FILTER_WX);
            checkBoth(prefix + compressed + "_   ", type | FILTER_WX);
            checkBoth(prefix + compressed + ">_P[", type);
            checkBoth(prefix + compressed + ">7P[Hello_", type);
            checkBoth(prefix + compressed + ">7P[Office_name", type);
        }
        for (char table : std::string("/\\AZ09"))
        {
            const std::string uncompressed = std::string("4903.50N") + table + "07201.75W";
            checkWeatherSymbol(prefix + uncompressed + "_", type);
            checkBoth(prefix + uncompressed + "_220/004" + weatherTail, type | FILTER_WX);
            checkBoth(prefix + uncompressed + "_.../...g...t077", type | FILTER_WX);
            checkBoth(prefix + uncompressed + ">Office_name", type);
        }
        // Both ends of the supported first-coordinate-digit range.
        checkBoth(prefix + "0903.50N/07201.75W_", type | FILTER_WX);
        checkBoth(prefix + "9000.00N/07201.75W_", type | FILTER_WX);
        for (char unsupported : std::string("k:@\xff"))
        {
            checkBoth(prefix + unsupported + "5L!!<*e7_7P[Hello_", type);
            checkBoth(prefix + unsupported + "903.50N/07201.75W_", type);
        }
        // Ignore a suffix beyond an embedded NUL in a non-weather position.
        checkBoth(prefix + "/5L!!<*e7>7P[" + std::string("\0rgPt_", 6), type);
        checkBoth(prefix + "4903.50N/07201.75W>" + std::string("\0rgPt_", 6), type);
        // The old forwarding heuristic remains specific to position DTIs.
        checkBoth(prefix + "4903.50N/07201.75W>Parking report",
                  type == FILTER_POSITION ? type | FILTER_WX : type);
    }
}
}

int main()
{
    const uint16_t positionWx = FILTER_POSITION | FILTER_WX;
    const uint16_t objectWx = FILTER_OBJECT | FILTER_WX;

    checkWeatherOffsets();

    // An underscore in the comment must not mark either frame as WX.
    checkReuse("!4903.50N/07201.75W>Office_name", FILTER_POSITION,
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
    checkReuse("!/5L!!<*e7_7P[g005t077h50b09900wRSW", positionWx,
               "!/5L!!<*e7", FILTER_POSITION);
    checkReuse(";HOME     *201208z/5L!!<*e7_7P[g005t077h50b09900wRSW", objectWx,
               ";HOME     _201208z/5L!!<*e7", FILTER_OBJECT);
    checkReuse(":W1AW     :PARM.RxTraffic", FILTER_TELEMETRY,
               ":W1AW     :Hi", FILTER_MESSAGE);
    checkReuse("}W1AW>APRS:!4903.50N/07201.75W>Office_name",
               FILTER_THIRDPARTY | FILTER_POSITION,
               "}W1AW>APRS:!4903.50N/07201.75W>",
               FILTER_THIRDPARTY | FILTER_POSITION);
    checkReuse("}W1AW>APRS:!4903.50N/07201.75W_c180s005g010t050",
               FILTER_THIRDPARTY | positionWx,
               "}W1AW>APRS:!4903.50N/07201.75W", FILTER_THIRDPARTY | FILTER_POSITION);
    checkReuse("}W1AW>APRS,TCPIP,W2AW*::W2AW     :PARM.RxTraffic",
               FILTER_THIRDPARTY | FILTER_TELEMETRY,
               "}W1AW>APRS,TCPIP,W2AW*::W2AW     :Hi", FILTER_THIRDPARTY | FILTER_MESSAGE);
    checkReuse("}W1AW>APRS,TCPIP,W2AW*:;HOME     *201208z4903.50N/07201.75W_c180s005g010t050",
               FILTER_THIRDPARTY | objectWx,
               "}W1AW>APRS,TCPIP,W2AW*:;HOME     *201208z/5L!!<*e7", FILTER_THIRDPARTY | FILTER_OBJECT);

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
        {":W1AW     :UNIT ready", FILTER_MESSAGE},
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
        {")HOME!4903.50N/07201.75W_220/004g005t077", FILTER_ITEM},
        {")HOME!/5L!!<*e7_7P[g005t077", FILTER_ITEM},
        {"!4903.50N\\07201.75WNV09/C10", FILTER_POSITION},
        {";HOME     *201208z4903.50N/07201.75W>", FILTER_OBJECT},
        {";HOME     *201208z/5L!!<*e7>7P[", FILTER_OBJECT},
        {";HOME     *201208z4903.50N/07201.75W_c180s005g010t050", objectWx},
        {"}W1AW>APRS:>Portable station", FILTER_THIRDPARTY | FILTER_STATUS},
        {"}W1AW>APRS:T#001,042,000,000,000,000,00000000",
         FILTER_THIRDPARTY | FILTER_TELEMETRY},
        {"}W1AW>APRS:}W2AW>APRS:=/5L!!<*e7_7P[g005t077",
         FILTER_THIRDPARTY | positionWx},
        // APRS-IS downlink fields include the original source and path.
        {"}W1AW-9>APRS,TCPIP,W2AW*:>Portable station", FILTER_THIRDPARTY | FILTER_STATUS},
        {"}W1AW-9>APRS,TCPIP,W2AW*::W2AW     :Hi", FILTER_THIRDPARTY | FILTER_MESSAGE},
        {"}W1AW-9>APRS,TCPIP,W2AW*:!4903.50N/07201.75W>", FILTER_THIRDPARTY | FILTER_POSITION},
        {"}W1AW-9>APRS,TCPIP,W2AW*:T#001,042,000,000,000,000,00000000",
         FILTER_THIRDPARTY | FILTER_TELEMETRY},
        {"}W1AW-9>APRS,TCPIP,W2AW*:;HOME     *201208z4903.50N/07201.75W_",
         FILTER_THIRDPARTY | objectWx},
        {"}W1AW>APRS", FILTER_THIRDPARTY},
        {"}W1AW>APRS:", FILTER_THIRDPARTY},
        {"}W1AW>APRS:Invalid", FILTER_THIRDPARTY},
        {"#Peet Bros", FILTER_WX},
        {"*Peet Bros", FILTER_WX},
        {"Invalid", 0},
    };
    for (const auto &example : examples)
        checkBoth(example.packet, example.type);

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
    // The length-aware receive path (including KISS) still stops at NUL.
    checkBoth("}W1AW-9>APRS,TCPIP,W2AW*:" + std::string("!rg\0Pt", 6),
              FILTER_THIRDPARTY | FILTER_POSITION);
    checkBoth("}W1AW-9>APRS,TCPIP,W2AW*:" + std::string("\0>Portable station", 18),
              FILTER_THIRDPARTY);

    for (const char *prefix : {"PARM", "UNIT", "EQNS", "BITS"})
    {
        const std::string packet = std::string(":W1AW     :") + prefix;
        checkBoth(packet, FILTER_MESSAGE);
        checkBoth(packet + " 3 ready", FILTER_MESSAGE);
        checkBoth(packet + ".", FILTER_TELEMETRY);
        checkBoth(packet.substr(0, packet.size() - 1), FILTER_MESSAGE);
        for (size_t i = 1; i < packet.size(); ++i)
        {
            std::string binary = packet;
            binary[i] = '\0';
            checkBoth(binary, FILTER_MESSAGE);
        }
    }

    std::string longPacket(244, 'x');
    longPacket[0] = '!';
    checkBoth(longPacket, FILTER_POSITION);
    longPacket.replace(240, 4, "rgPt");
    checkBoth(longPacket, positionWx);
    longPacket[239] = '\0';
    checkBoth(longPacket, FILTER_POSITION);

    std::puts("Packet classification and workspace reuse passed");
}
