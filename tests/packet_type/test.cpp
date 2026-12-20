#include <cassert>
#include <cstdio>
#include <cstring>

#include "aprs/packet_type.h"

namespace
{
void checkReuse(const char *longPacket, uint16_t longType,
                const char *shortPacket, uint16_t shortType)
{
    char workspace[300]{};
    for (int i = 0; i < 3; ++i)
    {
        std::strcpy(workspace, longPacket);
        assert(pkgType(workspace) == longType);
        // Reuse storage, writing only the current frame and its NUL.
        std::strcpy(workspace, shortPacket);
        assert(pkgType(workspace) == shortType);
    }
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
        {">Portable station", FILTER_STATUS},
        {"?APRS?", FILTER_QUERY},
        {")HOME!4903.50N/07201.75W>", FILTER_ITEM},
        {";HOME     *201208z4903.50N/07201.75W>", FILTER_OBJECT},
        {";HOME     *201208z/5L!!<*e7>7P[", FILTER_OBJECT},
        {";HOME     *201208z4903.50N/07201.75W_c180s005g010t050", objectWx},
        {"}W1AW>APRS:>Portable station", FILTER_THIRDPARTY | FILTER_STATUS},
        {"}W1AW>APRS:T#001,042,000,000,000,000,00000000",
         FILTER_THIRDPARTY | FILTER_TELEMETRY},
    };
    for (const auto &example : examples)
        assert(pkgType(example.packet) == example.type);

    std::puts("Packet classification and workspace reuse passed");
}
