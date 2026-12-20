#include "main.h"
#include "encoding.h"

// (2^31 / 180) / 380926 semicircles per Base 91 unit
static unsigned long b91val[4] = {23601572L, 259358L, 2851L, 32L};
// Constants for converting lat/lon to semicircles
static long valtable[] = {1193046471L, 119304647L, 11930465L, 1988411L, 198841L, 19884L, 1988L, 199L, 20L, 2L};

// Takes degrees and fractional minutes and returns 2^31/180 degrees
// West and South values are negative
long semicircles(char *degstr, char hemi)
{
    char dgt = 0, *p;
    long ltemp = 0;
    if (degstr[4] == '.')
        dgt++; // Skip hundreds place if we know we're doing latitude
    p = degstr;
    for (; dgt < 10; p++)
    {
        if (*p == '.')
            continue;
        if (!isdigit(*p))
            break;
        ltemp += (*p & 0x0f) * valtable[dgt];
        dgt++;
    }
    if (hemi)
        return -ltemp;
    return ltemp;
}

// Converts semicircles to Base 91 units (must be properly biased first)
// Non-reentrant use of ltemp, but we only call this function in one place
void base91encode(long ltemp, char *s)
{
    // (2^31 / 180) / 380926 semicircles per Base 91 unit
    unsigned char c;

    for (c = 0; c < 4; c++)
    {
        s[c] = '!';
        while (ltemp >= b91val[c])
        {
            // reset_watchdog;
            ltemp -= b91val[c];
            s[c]++;
        }
    }
}

size_t fw::aprs::encodeTelemetryBase91(uint16_t sequence, const uint16_t *values, size_t count,
                                      char *output, size_t capacity)
{
    if (!output || !capacity)
        return 0;
    output[0] = '\0';
    if (!values || !count || count > telemetryBase91Channels || sequence > telemetryBase91Max)
        return 0;

    const size_t length = 2 + 2 * (1 + count);
    if (capacity <= length)
        return 0;
    for (size_t i = 0; i < count; ++i)
        if (values[i] > telemetryBase91Max)
            return 0;

    output[0] = '|';
    output[1] = static_cast<char>(33 + sequence / 91);
    output[2] = static_cast<char>(33 + sequence % 91);
    for (size_t i = 0; i < count; ++i)
    {
        output[3 + 2 * i] = static_cast<char>(33 + values[i] / 91);
        output[4 + 2 * i] = static_cast<char>(33 + values[i] % 91);
    }
    output[length - 1] = '|';
    output[length] = '\0';
    return length;
}

/// Degrees to radians.
#define DEG2RAD(x) (x / 360 * 2 * PI)
/// Radians to degrees.
#define RAD2DEG(x) (x * (180 / PI))

// double direction(double lon0, double lat0, double lon1, double lat1)
// {
//     double direction;

//     /* Convert degrees into radians. */
//     lon0 = DEG2RAD(lon0);
//     lat0 = DEG2RAD(lat0);
//     lon1 = DEG2RAD(lon1);
//     lat1 = DEG2RAD(lat1);

//     /* Direction from Aviation Formulary V1.42 by Ed Williams by way of
//      * http://mathforum.org/library/drmath/view/55417.html */
//     direction = atan2(sin(lon1 - lon0) * cos(lat1), cos(lat0) * sin(lat1) - sin(lat0) * cos(lat1) * cos(lon1 - lon0));
//     if (direction < 0)
//     {
//         /* Make direction positive. */
//         direction += 2 * PI;
//     }

//     return RAD2DEG(direction);
// }

// double distance(double lon0, double lat0, double lon1, double lat1)
// {
//     double dlon;
//     double dlat;
//     double a, c;
//     /* Convert degrees into radians. */
//     lon0 = DEG2RAD(lon0);
//     lat0 = DEG2RAD(lat0);
//     lon1 = DEG2RAD(lon1);
//     lat1 = DEG2RAD(lat1);

//     /* Use the haversine formula for distance calculation
//      * http://mathforum.org/library/drmath/view/51879.html */
//     dlon = lon1 - lon0;
//     dlat = lat1 - lat0;
//     a = pow(sin(dlat / 2), 2) + cos(lat0) * cos(lat1) * pow(sin(dlon / 2), 2);
//     c = 2 * atan2(sqrt(a), sqrt(1 - a));

//     return c * 6366.71; /* in kilometers */
// }

String deg2lat(double deg)
{
    char sign;
    if (deg > 0.0F)
    {
        sign = 'N';
    }
    else
    {
        sign = 'S';
        deg *= -1;
    }

    uint id = (uint)floor(deg);
    uint im = (uint)((deg - (double)id) * 60);
    uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
    if (imm >= 100) { imm = 0; im++; }
    if (im >= 60)   { im = 0;  id++; }
    char dmm[10];
    sprintf(dmm, "%02d%02d.%02d%c", id, im, imm, sign);
    return String(dmm);
}

void deg2lat(char *dmm, double deg)
{
    char sign;
    if (deg > 0.0F)
    {
        sign = 'N';
    }
    else
    {
        sign = 'S';
        deg *= -1;
    }

    uint id = (uint)floor(deg);
    uint im = (uint)((deg - (double)id) * 60);
    uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
    if (imm >= 100) { imm = 0; im++; }
    if (im >= 60)   { im = 0;  id++; }
    sprintf(dmm, "%02d%02d.%02d%c", id, im, imm, sign);
}

String deg2lon(double deg)
{
    char sign;
    if (deg > 0.0F)
    {
        sign = 'E';
    }
    else
    {
        sign = 'W';
        deg *= -1;
    }
    uint id = (uint)floor(deg);
    uint im = (uint)((deg - (double)id) * 60);
    uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
    if (imm >= 100) { imm = 0; im++; }
    if (im >= 60)   { im = 0;  id++; }
    char dmm[10];
    sprintf(dmm, "%03d%02d.%02d%c", id, im, imm, sign);
    return String(dmm);
}

void deg2lon(char *dmm, double deg)
{
    char sign;
    if (deg > 0.0F)
    {
        sign = 'E';
    }
    else
    {
        sign = 'W';
        deg *= -1;
    }
    uint id = (uint)floor(deg);
    uint im = (uint)((deg - (double)id) * 60);
    uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
    if (imm >= 100) { imm = 0; im++; }
    if (im >= 60)   { im = 0;  id++; }
    sprintf(dmm, "%03d%02d.%02d%c", id, im, imm, sign);
}
