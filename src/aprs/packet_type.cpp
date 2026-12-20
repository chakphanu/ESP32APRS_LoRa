#include "aprs/packet_type.h"
#include <cstring>

namespace
{
constexpr size_t unknownLength = SIZE_MAX;
}

uint16_t pkgType(const char *raw) noexcept
{
    return pkgType(raw, unknownLength);
}

uint16_t pkgType(const char *raw, size_t length) noexcept
{
    uint16_t type = 0;

    if (*raw == 0)
        return 0;

    const char packettype = raw[0];
    const char *body = &raw[1];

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
        const size_t bodyLength = length == unknownLength ? strnlen(body, 26) : length - 1;
        type |= FILTER_POSITION;
        // Check the earliest matching offset first: an embedded NUL that
        // hides this candidate will also hide any later candidate.
        const bool untimed = packettype == '!' || packettype == '=';
        size_t weatherOffset = 0;
        if (untimed && bodyLength > 10 && body[10] == '_')
            weatherOffset = 10;
        else if (bodyLength > 16 && body[16] == '_')
            weatherOffset = 16;
        else if (untimed && bodyLength > 18 && body[18] == '_')
            weatherOffset = 18;
        else if (bodyLength > 25 && body[25] == '_')
            weatherOffset = 25;
        if (weatherOffset && (length == unknownLength || !memchr(body, 0, weatherOffset)))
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
        if ((length == unknownLength ? strnlen(body, 36) == 36 : length > 36) &&
            body[35] == '_' && (length == unknownLength || !memchr(body, 0, 35)))
            type |= FILTER_WX;
        break;
    case ')':
        type |= FILTER_ITEM;
        break;
    case '}':
    {
        type |= FILTER_THIRDPARTY;
        const char *ptr = strchr(raw, ':');
        if (ptr != NULL)
        {
            ptr++;
            type |= pkgType(ptr, length == unknownLength ? unknownLength : length - (ptr - raw));
        }
        break;
    }
    case 'T':
        type |= FILTER_TELEMETRY;
        break;
    case '#': /* Peet Bros U-II Weather Station */
    case '*': /* Peet Bros U-I  Weather Station */
    case '_': /* Weather report without position */
        type |= FILTER_WX;
        break;
    default:
        type = 0;
        break;
    }
    return type;
}
