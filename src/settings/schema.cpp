#include "settings/schema.h"
#include "pins.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace fw::settings {
namespace {

template <typename T> T load(const void *draft, const Field &field)
{
    T value;
    std::memcpy(&value, static_cast<const char *>(draft) + field.offset, sizeof(value));
    return value;
}

template <typename T> void store(void *draft, const Field &field, double number)
{
    const T value = static_cast<T>(number);
    std::memcpy(static_cast<char *>(draft) + field.offset, &value, sizeof(value));
}

void storeNumber(const Field &field, void *draft, double value)
{
    switch (field.store)
    {
    case Store::Bool: return store<bool>(draft, field, value);
    case Store::U8: return store<uint8_t>(draft, field, value);
    case Store::I8: return store<int8_t>(draft, field, value);
    case Store::U16: return store<uint16_t>(draft, field, value);
    case Store::I32: return store<int32_t>(draft, field, value);
    case Store::U32: return store<uint32_t>(draft, field, value);
    case Store::F32: return store<float>(draft, field, value);
    case Store::Chars: break;
    }
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isLetter(char c) { return (c | 0x20) >= 'a' && (c | 0x20) <= 'z'; }

bool isSymbol(const char *text, size_t length)
{
    const bool overlay = (text[0] >= 'A' && text[0] <= 'Z') || (text[0] >= '0' && text[0] <= '9');
    return length == 2 && (overlay || text[0] == '/' || text[0] == '\\') && text[1] > ' ' && text[1] < 0x7f;
}

bool isHexDigit(char c) { return isDigit(c) || ((c | 0x20) >= 'a' && (c | 0x20) <= 'f'); }

// The length of the call sign in front of a good SSID, and otherwise the whole length.
size_t callLength(const char *text, size_t length)
{
    for (size_t i = length > 3 ? length - 3 : 0; i + 1 < length; ++i)
        if (text[i] == '-')
            return i;
    return length;
}

Issue assignText(const Field &field, void *draft, const Value &value)
{
    const char *text = value.type == Value::Type::Null ? "" : value.text;
    if (value.type != Value::Type::Text && value.type != Value::Type::Null)
        return Issue::WrongType;
    size_t length = std::strlen(text);
    if (field.traits & Host)
        trimHost(text, length);
    if (length >= field.size || (field.max && length > field.max))
        return Issue::TooLong;
    const bool call = field.traits & (Call | Station), symbol = field.traits & Symbol;
    const size_t base = field.traits & Station ? callLength(text, length) : length;
    if ((call || symbol || field.traits & Needed) && !length)
        return Issue::Missing;
    if (symbol && !isSymbol(text, length))
        return Issue::BadText;
    for (const char *c = text; c < text + length; ++c)
        if (call && c == text + base)
            continue; // the dash before the SSID
        else if (call ? !isLetter(*c) && !isDigit(*c) : static_cast<unsigned char>(*c) < 0x20 || *c == 0x7f)
            return Issue::BadText;
        else if (field.traits & Host && *c == ' ')
            return Issue::BadText;
        else if ((field.traits & Digits && !isDigit(*c)) || (field.traits & HexDigits && !isHexDigit(*c)))
            return Issue::BadText;
    if (length && base < (call ? 3 : field.min))
        return Issue::TooShort;
    // Clear the rest, because sameValues() compares the whole array.
    char *target = static_cast<char *>(draft) + field.offset;
    std::memset(target, 0, field.size);
    std::memcpy(target, text, length);
    if (call)
        for (char *c = target; *c; ++c)
            *c = isLetter(*c) ? *c & ~0x20 : *c;
    return Issue::None;
}

constexpr const char *issueNames[] = {"", "wrong_type", "out_of_range", "not_an_option", "too_long", "bad_text", "missing", "too_short", "bad_address", "bad_key", "bad_pin", "fixed_pin"};

// Four decimal numbers up to 255. The network library reads 010 as 8.
bool isAddress(const char *text, size_t length)
{
    const char *const end = text + length;
    for (int part = 0; part < 4; ++part)
    {
        unsigned value = 0, digits = 0;
        const bool zero = text < end && *text == '0';
        for (; text < end && isDigit(*text) && digits < 3; ++text, ++digits)
            value = value * 10 + (*text - '0');
        if (!digits || (zero && digits > 1) || value > 255 || (part < 3 && (text == end || *text++ != '.')))
            return false;
    }
    return text == end;
}

// 32 bytes are 43 characters and one to fill up.
bool isNetwork(const char *text, size_t length)
{
    size_t slash = 0;
    while (slash < length && text[slash] != '/')
        ++slash;
    const size_t digits = slash < length ? length - slash - 1 : 0;
    if (!digits || digits > 2 || (digits == 2 && text[slash + 1] == '0') || !isAddress(text, slash))
        return false;
    unsigned prefix = 0;
    for (size_t i = slash + 1; i < length; ++i)
    {
        if (!isDigit(text[i]))
            return false;
        prefix = prefix * 10 + (text[i] - '0');
    }
    return prefix <= 32;
}

bool isKey(const char *text, size_t length)
{
    if (length != 44 || text[43] != '=')
        return false;
    for (unsigned i = 0; i < 43; ++i)
        if (!isLetter(text[i]) && !isDigit(text[i]) && text[i] != '+' && text[i] != '/')
            return false;
    return true;
}

} // namespace

void trimHost(const char *&text, size_t &length)
{
    for (; length && *text == ' '; ++text)
        --length;
    while (length && text[length - 1] == ' ')
        --length;
}

unsigned find(const Group &group, const char *key)
{
    unsigned index = 0;
    while (index < group.count && std::strcmp(group.fields[index].key, key))
        ++index;
    return index;
}

Limits limitsOf(const Group &group, unsigned index, const void *draft)
{
    Limits limits{group.fields[index].min, group.fields[index].max};
    limits.hex = group.fields[index].traits & Hex;
    if (group.fields[index].traits & Ssid)
    {
        // APRS-IS takes no longer name than "HS5TQAB-1" or "HS5TQA-15".
        size_t length;
        textOf(group.fields[index - 1], draft, length);
        limits.max = length <= 6 ? 15 : length == 7 ? 9 : 0;
    }
    if (group.narrow)
        group.narrow(index, draft, limits);
    return limits;
}

double numberOf(const Field &field, const void *draft)
{
    switch (field.store)
    {
    // Not as bool: a damaged byte other than 0 and 1 has no defined value.
    case Store::Bool: return load<uint8_t>(draft, field) != 0;
    case Store::U8: return load<uint8_t>(draft, field);
    case Store::I8: return load<int8_t>(draft, field);
    case Store::U16: return load<uint16_t>(draft, field);
    case Store::I32: return load<int32_t>(draft, field);
    case Store::U32: return load<uint32_t>(draft, field);
    case Store::F32: return load<float>(draft, field);
    case Store::Chars: break;
    }
    return 0;
}

const char *textOf(const Field &field, const void *draft, size_t &length)
{
    const char *text = static_cast<const char *>(draft) + field.offset;
    length = strnlen(text, field.size);
    return text;
}

Issue assign(const Field &field, void *draft, const Value &value)
{
    if (field.store == Store::Chars)
        return assignText(field, draft, value);
    if (value.type != (field.kind == Kind::Flag ? Value::Type::Flag : Value::Type::Number))
        return Issue::WrongType;
    // Written so that a value that is not a number fails too.
    if (!(value.number >= field.min && value.number <= field.max))
        return Issue::OutOfRange;
    if ((field.traits & Whole) && value.number != std::floor(value.number))
        return Issue::WrongType;
    storeNumber(field, draft, value.number);
    return Issue::None;
}

Issue check(const Group &group, unsigned index, const void *draft)
{
    const Field &field = group.fields[index];
    const Limits limits = limitsOf(group, index, draft);
    if (!limits.active)
        return Issue::None;
    if (field.store == Store::Chars)
    {
        size_t length;
        const char *text = textOf(field, draft, length);
        if (!length)
            return limits.needed ? Issue::Missing : Issue::None;
        if (field.traits & Ip && !isAddress(text, length))
            return Issue::BadAddress;
        if (field.traits & Network && !isNetwork(text, length))
            return Issue::BadAddress;
        return field.traits & Key && !isKey(text, length) ? Issue::BadKey : Issue::None;
    }
    const double value = numberOf(field, draft);
    if (field.traits & Pin && value >= 0 && !usablePin(static_cast<int>(value)))
        return Issue::BadPin;
    if (!limits.options.count)
    {
        if (!(value >= limits.min && value <= limits.max))
            return Issue::OutOfRange;
        return limits.step && std::fmod(value, limits.step) != 0 ? Issue::NotAnOption : Issue::None;
    }
    return limits.options.contains(value) ? Issue::None : Issue::NotAnOption;
}

bool Options::contains(double value) const
{
    for (unsigned i = 0; i < count; ++i)
        // RadioLib compares its lists with the same tolerance.
        if (std::fabs(items[i].value - value) <= 0.001)
            return true;
    return false;
}

bool accept(const Group &group, const void *before, const void *draft, uint32_t changed, Issue *issues)
{
    bool good = true;
    for (unsigned i = 0; i < group.count; ++i)
    {
        const bool sent = changed & (1u << i);
        if (!sent || issues[i] == Issue::None)
            issues[i] = check(group, i, draft);
        if (issues[i] != Issue::None && (sent || check(group, i, before) == Issue::None))
            good = false;
    }
    return good;
}

size_t liveOffset(const Group &group, unsigned index, unsigned row)
{
    if (!group.places)
        return group.fields[index].offset;
    return group.places[index].offset + row * group.places[index].stride;
}

void readLive(const Group &group, const void *live, void *draft, unsigned row)
{
    if (group.read)
        return group.read(live, draft, row);
    for (unsigned i = 0; i < group.count; ++i)
        std::memcpy(static_cast<char *>(draft) + group.fields[i].offset,
                    static_cast<const char *>(live) + liveOffset(group, i, row), group.fields[i].size);
}

void writeLive(const Group &group, void *live, const void *draft, unsigned row)
{
    if (group.write)
        return group.write(live, draft, row);
    for (unsigned i = 0; i < group.count; ++i)
        std::memcpy(static_cast<char *>(live) + liveOffset(group, i, row),
                    static_cast<const char *>(draft) + group.fields[i].offset, group.fields[i].size);
}

uint32_t tagOf(const Group &group, const void *draft, uint64_t salt)
{
    // FNV-1a
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < group.count; ++i)
    {
        const Field &field = group.fields[i];
        size_t length = field.size;
        const char *bytes = static_cast<const char *>(draft) + field.offset;
        char number[16];
        if (field.store == Store::Chars)
            bytes = textOf(field, draft, length);
        else if (field.store == Store::F32)
        {
            // Nine digits tell each float from the next one, and the settings file keeps them.
            length = std::snprintf(number, sizeof(number), "%.9g", numberOf(field, draft));
            bytes = number;
        }
        if (field.kind == Kind::Secret)
        {
            uint64_t mixed = salt;
            for (size_t n = 0; n < length; ++n)
                mixed = (mixed ^ uint8_t(bytes[n])) * 1099511628211u;
            mixed ^= mixed >> 32;
            length = length ? 4 : 0;
            std::memcpy(number, &mixed, 4);
            bytes = number;
        }
        for (size_t n = 0; n < length; ++n)
            hash = (hash ^ uint8_t(bytes[n])) * 16777619u;
        hash = (hash ^ 0xffu) * 16777619u; // the end of a text
    }
    return hash;
}

bool sameValues(const Group &group, const void *one, const void *other)
{
    for (unsigned i = 0; i < group.count; ++i)
    {
        const Field &field = group.fields[i];
        if (std::memcmp(static_cast<const uint8_t *>(one) + field.offset, static_cast<const uint8_t *>(other) + field.offset, field.size))
            return false;
    }
    return true;
}

const char *issueName(Issue issue)
{
    return issueNames[static_cast<unsigned>(issue)];
}

} // namespace fw::settings
