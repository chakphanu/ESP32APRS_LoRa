#pragma once

#include <cstring>
#include <string_view>

namespace fw::at {

enum class Form { Invalid, Execute, Query, Set };

struct Request
{
    Form form = Form::Invalid;
    std::string_view name;
    const char *value = nullptr;
};

// The caller owns the trimmed, NUL-terminated line. Do not queue these views.
// Only the first operator is syntax. Quoting and conversion belong to the field.
inline Request parse(const char *line)
{
    constexpr char prefix[] = "AT+";
    if (std::strncmp(line, prefix, sizeof(prefix) - 1) != 0)
        return {};

    const char *name = line + sizeof(prefix) - 1;
    const char *op = std::strpbrk(name, "=?");
    if (!*name || op == name)
        return {};
    if (!op)
        return {Form::Execute, name};

    const std::string_view key(name, static_cast<size_t>(op - name));
    if (*op == '=')
        return {Form::Set, key, op + 1};
    if (op[1] == '\0')
        return {Form::Query, key};
    return {};
}

} // namespace fw::at
