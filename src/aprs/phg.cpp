#include "aprs/phg.h"

namespace fw::aprs {

// Returns the code of a character from '0' up to the given limit, otherwise -1.
static int code(char c, int limit)
{
    const int value = static_cast<unsigned char>(c) - '0';
    return value >= 0 && value <= limit ? value : -1;
}

Phg decodePhg(const char *digits)
{
    const int power = code(digits[0], 9);
    // Characters above '9' stand for balloons and satellites. Code 27 is the
    // last height in feet that fits, far above any orbit.
    const int height = code(digits[1], 27);
    const int gain = code(digits[2], 9);
    const int directivity = code(digits[3], 8);
    return {power < 0 ? -1 : power * power,
            height < 0 ? -1 : int32_t(10) << height,
            gain,
            directivity < 0 ? -1 : directivity * 45};
}

} // namespace fw::aprs
