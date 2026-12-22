#pragma once

#include <Arduino.h>
#include <cstring>

namespace fw::web {

// The path of a file that a client names, "a/b.csv" or "/a/b.csv". Empty for a name with an
// empty part, "." or "..": the file system would resolve it, and a file with a special
// treatment would be found by a second name.
inline String storagePath(const String &name)
{
    const char *part = name.c_str();
    if (!part)
        return String();
    if (*part == '/')
        ++part;
    for (;; ++part)
    {
        const size_t length = std::strcspn(part, "/");
        if (!length || (part[0] == '.' && (length == 1 || (length == 2 && part[1] == '.'))))
            return String();
        part += length;
        if (!*part)
            break;
    }
    return name[0] == '/' ? name : "/" + name;
}

} // namespace fw::web
