#include "aprs/telemetry_owner.h"
#include <cctype>
#include <cstring>

namespace fw::aprs {

static Tnc2Payload readHeader(const char *raw, size_t length)
{
    const char *colon = static_cast<const char *>(memchr(raw, ':', length));
    if (!colon || colon + 1 == raw + length)
        return {};
    const char *gt = static_cast<const char *>(memchr(raw, '>', colon - raw));
    if (!gt || gt == raw || gt + 1 == colon)
        return {};
    return {raw, gt, colon + 1, raw + length};
}

Tnc2Payload tnc2Payload(const char *raw, size_t length, bool unwrap)
{
    if (!raw || !length)
        return {};
    auto payload = readHeader(raw, length);
    if (unwrap && payload.info && *payload.info == '}')
        payload = readHeader(payload.info + 1, payload.end - payload.info - 1);
    return payload;
}

bool sourceCall(const Tnc2Payload &payload, char (&call)[10])
{
    const size_t length = payload.sourceEnd - payload.source;
    if (length < 3 || length >= sizeof(call))
        return false;
    for (const char *p = payload.source; p < payload.sourceEnd; ++p)
        if (!isalnum(static_cast<unsigned char>(*p)) && (*p != '-' || p == payload.source || p + 1 == payload.sourceEnd))
            return false;
    memcpy(call, payload.source, length);
    call[length] = 0;
    return true;
}

static bool copyName(char (&dest)[10], const char *name, size_t length, bool trim)
{
    if (trim)
        while (length && name[length - 1] == ' ')
            --length;
    if (!length || length >= sizeof(dest))
        return false;
    for (size_t i = 0; i < length; ++i)
        if (name[i] < 0x20 || name[i] > 0x7e)
            return false;
    memcpy(dest, name, length);
    dest[length] = '\0';
    return true;
}

bool objectName(const Tnc2Payload &payload, char (&name)[10])
{
    if (!payload.info)
        return false;
    const char *body = payload.info + 1;
    const size_t length = payload.end - body;
    if (*payload.info == ';')
    {
        if (length < 10 || (body[9] != '*' && body[9] != '_'))
            return false;
        return copyName(name, body, 9, true);
    }
    if (*payload.info == ')')
    {
        size_t n = 0;
        while (n < length && n <= 9 && body[n] != '!' && body[n] != '_')
            ++n;
        if (n < 3 || n > 9 || n == length)
            return false;
        return copyName(name, body, n, false);
    }
    return false;
}

static bool isDefinition(const Tnc2Payload &payload)
{
    const char *info = payload.info;
    return payload.end - info >= 16 && info[0] == ':' && info[10] == ':' &&
        (!memcmp(info + 11, "PARM.", 5) || !memcmp(info + 11, "UNIT.", 5) ||
         !memcmp(info + 11, "EQNS.", 5) || !memcmp(info + 11, "BITS.", 5));
}

bool mayHaveTelemetry(const Tnc2Payload &payload)
{
    if (!payload.info || *payload.info == '}')
        return false;
    const char *info = payload.info;
    const size_t length = payload.end - info;
    return (length >= 2 && info[0] == 'T' && info[1] == '#') ||
           isDefinition(payload) || memchr(info, '|', length);
}

bool telemetryOwner(const Tnc2Payload &payload, TelemetryOwner &owner)
{
    owner = {};
    if (!payload.info || *payload.info == '}')
        return false;
    const char *info = payload.info;
    if (isDefinition(payload))
    {
        // The addressee identifies a station. A name alone does not identify
        // a particular object/item and its publishing station.
        return copyName(owner.callsign, info + 1, 9, true);
    }
    if (!copyName(owner.callsign, payload.source, payload.sourceEnd - payload.source, false))
        return false;
    if (*info == ';' || *info == ')')
    {
        if (!objectName(payload, owner.name))
            return false;
        owner.kind = *info == ';' ? TelemetryKind::Object : TelemetryKind::Item;
    }
    return true;
}

} // namespace fw::aprs
