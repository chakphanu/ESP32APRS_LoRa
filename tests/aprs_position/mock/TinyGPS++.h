#pragma once

// Only the frozen baseline uses this mock. No parser is linked in the candidate.
#include "position/data.h"

struct TinyGPSPlus
{
    struct Location {
        bool valid;
        double latitude, longitude;
        bool isValid() const { return valid; }
        double lat() const { return latitude; }
        double lng() const { return longitude; }
    } location{};
    struct Altitude {
        bool valid;
        double cm;
        bool isValid() const { return valid; }
        double meters() const { return cm / 100.0; }
        double feet() const { return 3.2808399 * cm / 100.0; }
    } altitude{};
    struct Speed {
        int32_t centiKnots;
        double knots() const { return centiKnots / 100.0; }
        double kmph() const { return 1.852 * centiKnots / 100.0; }
    } speed{};
    struct Course {
        double degrees;
        double deg() const { return degrees; }
    } course{};
};

extern TinyGPSPlus gps;
