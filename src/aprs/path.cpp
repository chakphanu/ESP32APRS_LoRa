#include "aprs/path.h"
#include "config.h"
#include <cstring>

namespace fw::aprs {

std::string_view getPathView(int idx)
{
    switch (idx)
    {
    case 0: // OFF
        return "";
    case 1: // DST-TRACE1
        return "DST1";
    case 2: // DST-TRACE2
        return "DST2";
    case 3: // DST-TRACE3
        return "DST3";
    case 4: // DST-TRACE4
        return "DST4";
    case 5: // TRACE1-1
        return "TRACE1-1";
    case 6:
        return "TRACE2-2";
    case 7:
        return "TRACE3-3";
    case 8:
        return "WIDE1-1";
    case 9:
        return "RFONLY";
    case 10:
        return "RELAY";
    case 11:
        return "GATE";
    case 12:
        return "ECHO";
    case 13: // UserDefine1
    case 14: // UserDefine2
    case 15: // UserDefine3
    case 16: // UserDefine4
    {
        const auto &path = config.path[idx - 13];
        return std::string_view(path, strnlen(path, sizeof(path)));
    }
    default:
        return "WIDE1-1";
    }
}

} // namespace fw::aprs

String getPath(int idx)
{
    const auto path = fw::aprs::getPathView(idx);
    return String(path.data(), path.size());
}
