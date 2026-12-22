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

// Writes a text as one value of a URL query: every byte but a letter, a digit and
// -._~ becomes %XX, so the result is also safe in HTML. Same rules as escapeHtml().
inline size_t escapeUrl(const char *text, size_t length, char *out, size_t capacity)
{
    constexpr char hex[] = "0123456789ABCDEF";
    size_t used = 0;
    if (!capacity)
        return 0;
    for (size_t i = 0; i < length && text[i]; ++i)
    {
        const unsigned char c = text[i];
        const unsigned char letter = c | 0x20;
        const bool plain = (letter >= 'a' && letter <= 'z') || (c >= '0' && c <= '9') || std::strchr("-._~", c);
        if ((plain ? 1u : 3u) >= capacity - used)
            break;
        if (!plain)
        {
            out[used++] = '%';
            out[used++] = hex[c >> 4];
        }
        out[used++] = plain ? c : hex[c & 15];
    }
    out[used] = '\0';
    return used;
}

// Room for a text in which every character needs an entity.
template <size_t N> struct Escaped
{
    char text[N * 5 + 1];
};

// Text of a setting as printf argument: escaped(config.host_name).text. It lives
// until the end of the statement. The field needs no terminator.
template <size_t N> Escaped<N> escaped(const char *text)
{
    Escaped<N> result;
    escapeHtml(text, N, result.text, sizeof(result.text));
    return result;
}
template <size_t N> Escaped<N> escaped(const char (&field)[N])
{
    return escaped<N>(static_cast<const char *>(field));
}
inline Escaped<1> escaped(char c)
{
    return escaped<1>(&c);
}

} // namespace fw::web
