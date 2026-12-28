#pragma once

#include "json_object.h"
#include "storage/flash_gate.h"
#include <LITTLEFS.h>

namespace fw::web {

// Used and total bytes of the files, null during a format: the file system would keep the
// request waiting until the end of it, and with it every page.
inline void describeStorage(JsonObject &json, const char *used, const char *total)
{
    const storage::FlashUse flash;
    const bool known = static_cast<bool>(flash);
    json.real(used, known, known ? LITTLEFS.usedBytes() : 0, 0);
    json.real(total, known, known ? LITTLEFS.totalBytes() : 0, 0);
}

} // namespace fw::web
