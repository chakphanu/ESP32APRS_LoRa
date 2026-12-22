#include "gnss/clock.h"

#include <cstdlib>
#include <ctime>
#include <sys/time.h>
#ifdef PCF85063
#include "pcf85063.h"
#endif

bool fw::gnss::syncClock(const tmElements_t &utc)
{
    tmElements_t fields = utc;
    const time_t receiver = makeTime(fields);
    if (receiver <= 1700000000) // It does not know the date yet.
        return false;
    setTime(receiver); // The display counts the uptime with this clock.
    if (std::llabs(static_cast<long long>(receiver) - time(nullptr)) <= 2)
        return false;
    const timeval now{receiver, 0};
    settimeofday(&now, nullptr);
#ifdef PCF85063
    pcf85063SaveSystemTime();
#endif
    return true;
}
