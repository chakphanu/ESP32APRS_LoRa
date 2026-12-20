#include "radio/power.h"

// Combined TX power with its unit (radio setting + external PA gain, capped at
// the PA output limit): "100 mW", "1000 mW" or "1.25 W" above 1000 mW.
String txPowerText(int powerDbm, int paDbm, int maxDbm)
{
    int totalDbm = powerDbm + paDbm;
    if (totalDbm > maxDbm)
        totalDbm = maxDbm;
    float mw = pow(10.0, totalDbm / 10.0);
    if (mw >= 1000.0f)
        return String(mw / 1000.0f, 2) + "W";
    //int dec = (mw < 10.0f) ? 2 : ((mw < 100.0f) ? 1 : 0);
    return String(mw, 0) + "mW";
}

// Combined TX power for display, e.g. "+30 dBm (1000 mW)".
String txPowerString(int powerDbm, int paDbm, int maxDbm)
{
    int totalDbm = powerDbm + paDbm;
    if (totalDbm > maxDbm)
        totalDbm = maxDbm;
    String str = (totalDbm >= 0) ? "+" : "";
    str += String(totalDbm);
    str += "dBm(";
    str += txPowerText(powerDbm, paDbm, maxDbm);
    str += ")";
    return str;
}
