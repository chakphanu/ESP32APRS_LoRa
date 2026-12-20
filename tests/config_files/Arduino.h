#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

// Model the invalid String state produced by a failed Arduino allocation.
class String : public std::string
{
    bool valid_ = true;

public:
    String(const char *value = "") : std::string(value ? value : ""), valid_(value != nullptr) {}
    String(const std::string &value) : std::string(value) {}
    const char *c_str() const { return valid_ ? std::string::c_str() : nullptr; }
};

inline String operator+(const char *prefix, const String &value)
{
    if (!value.c_str())
        return String(nullptr);
    return String(prefix + static_cast<const std::string &>(value));
}
