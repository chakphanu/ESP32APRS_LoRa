#include "aprs/packet_type.h"
#include "position_format.h"
#include <cstring>

namespace
{
constexpr size_t unknownLength = SIZE_MAX;

bool hasWeatherSymbol(const char *body, size_t length, size_t positionOffset) noexcept
{
    const size_t bodyLength = length == unknownLength ? strnlen(body, positionOffset + 19) : length - 1;
    if (bodyLength <= positionOffset)
        return false;

    // APRS101: the first position byte selects the format and symbol offset.
    const char first = body[positionOffset];
    size_t symbolOffset = positionOffset;
    if (fw::aprs::isCompressedSymbolTable(first))
        symbolOffset += 9;
    else if (first >= '0' && first <= '9')
        symbolOffset += 18;
    else
        return false;

    // With a known length, inspect the prefix for embedded NUL only if the
    // symbol matches. strnlen already accounted for NUL in the string path.
    return bodyLength > symbolOffset && body[symbolOffset] == '_' &&
           (length == unknownLength || !memchr(body, 0, symbolOffset));
}
}

uint16_t pkgType(const char *raw) noexcept
{
    return pkgType(raw, unknownLength);
}

uint16_t pkgType(const char *raw, size_t length) noexcept
{
    uint16_t type = 0;

    // Retain the outer flag while advancing to the inner information field.
    // Searching for the separator stops at NUL in both overloads.
    while (*raw == '}')
    {
        type |= FILTER_THIRDPARTY;
        const char *payload = strchr(raw, ':');
        if (payload == NULL)
            return type;

        ++payload;
        if (length != unknownLength)
            length -= payload - raw;
        raw = payload;
    }

    const char packettype = raw[0];
    const char *body = raw + 1;

    switch (packettype)
    {
    case '$': // NMEA
        type |= FILTER_POSITION;
        break;
    case 0x27: /* ' */
    case 0x60: /* ` */
        type |= FILTER_POSITION;
        type |= FILTER_MICE;
        break;
    case '!':
    case '=':
    case '/':
    case '@':
    {
        type |= FILTER_POSITION;
        const size_t positionOffset = packettype == '/' || packettype == '@' ? 7 : 0;
        if (hasWeatherSymbol(body, length, positionOffset))
        {
            type |= FILTER_WX;
            break;
        }
        if (strchr(body, 'r') != NULL)
        {
            if (strchr(body, 'g') != NULL)
            {
                if (strchr(body, 't') != NULL)
                {
                    if (strchr(body, 'P') != NULL)
                    {
                        type |= FILTER_WX;
                    }
                }
            }
        }
        break;
    }
    case ':':
        if ((length == unknownLength ? strnlen(body, 14) == 14 : length > 14) && body[9] == ':' &&
            (memcmp(body + 10, "PARM", 4) == 0 ||
             memcmp(body + 10, "UNIT", 4) == 0 ||
             memcmp(body + 10, "EQNS", 4) == 0 ||
             memcmp(body + 10, "BITS", 4) == 0) &&
            (length == unknownLength || !memchr(body, 0, 9)))
        {
            type |= FILTER_TELEMETRY;
        }
        else
        {
            type |= FILTER_MESSAGE;
        }
        break;
    case '{': // User defind
    case '<': // statcapa
    case '>':
        type |= FILTER_STATUS;
        break;
    case '?':
        type |= FILTER_QUERY;
        break;
    case ';':
        type |= FILTER_OBJECT;
        if (hasWeatherSymbol(body, length, 17))
            type |= FILTER_WX;
        break;
    case ')':
        type |= FILTER_ITEM;
        break;
    case 'T':
        type |= FILTER_TELEMETRY;
        break;
    case '#': /* Peet Bros U-II Weather Station */
    case '*': /* Peet Bros U-I  Weather Station */
    case '_': /* Weather report without position */
        type |= FILTER_WX;
        break;
    default:
        break;
    }
    return type;
}
