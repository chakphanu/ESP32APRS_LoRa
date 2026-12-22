#pragma once

#include <cstddef>
#include <cstring>

namespace fw::web {

// The text that replaces c in HTML, empty for a control character that is
// dropped, or nullptr when c stays as it is. The result is safe in an element,
// in a quoted attribute and in a JSON string that a script puts into the page.
constexpr const char *htmlEntity(char c)
{
    switch (c)
    {
    case '&': return "&amp;";
    case '<': return "&lt;";
    case '>': return "&gt;";
    case '"': return "&#34;";
    case '\'': return "&#39;";
    case '\\': return "&#92;";
    case '\t': return "&#9;";
    default: return static_cast<unsigned char>(c) < 32 ? "" : nullptr;
    }
}

// Escapes up to length bytes and stops at a terminator. A result that does not
// fit in capacity ends before the first character without room.
// Returns the length without the terminator.
inline size_t escapeHtml(const char *text, size_t length, char *out, size_t capacity)
{
    size_t used = 0;
    if (!capacity)
        return 0;
    for (size_t i = 0; i < length && text[i]; ++i)
    {
        const char *entity = htmlEntity(text[i]);
        const size_t size = entity ? std::strlen(entity) : 1;
        if (size >= capacity - used)
            break;
        std::memcpy(out + used, entity ? entity : text + i, size);
        used += size;
    }
    out[used] = '\0';
    return used;
}

} // namespace fw::web
