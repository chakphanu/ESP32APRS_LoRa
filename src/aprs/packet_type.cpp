#include "aprs/packet_type.h"
#include <cstring>

uint16_t pkgType(const char *raw) noexcept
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
        // The existing classifier examines offsets through body[25].
        const size_t bodyLength = strnlen(body, 26);
        type |= FILTER_POSITION;
        if ((packettype == '!' || packettype == '=') &&
            ((bodyLength > 18 && body[18] == '_') ||
             (bodyLength > 10 && body[10] == '_')))
        {
            type |= FILTER_WX;
            break;
        }
        if ((bodyLength > 25 && body[25] == '_') ||
            (bodyLength > 16 && body[16] == '_'))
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
        if (strnlen(body, 14) == 14 && body[9] == ':' &&
            (memcmp(body + 10, "PARM", 4) == 0 ||
             memcmp(body + 10, "UNIT", 4) == 0 ||
             memcmp(body + 10, "EQNS", 4) == 0 ||
             memcmp(body + 10, "BITS", 4) == 0))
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
        if (strnlen(body, 36) == 36 && body[35] == '_')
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
            type |= pkgType(ptr);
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
