#include "encoding.h"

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
