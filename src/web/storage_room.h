#pragma once

#include "config_files.h"
#include "json_object.h"
#include <LITTLEFS.h>

namespace fw::web {

// Used and total bytes of the files, null during a format: the file system would keep the
// request waiting until the end of it, and with it every page. For the task of the web
// server, where a format begins too, so it cannot begin in between.
inline void describeStorage(JsonObject &json, const char *used, const char *total)
{
    const bool known = !storageFormats();
    json.real(used, known, known ? LITTLEFS.usedBytes() : 0, 0);
    json.real(total, known, known ? LITTLEFS.totalBytes() : 0, 0);
}

} // namespace fw::web
