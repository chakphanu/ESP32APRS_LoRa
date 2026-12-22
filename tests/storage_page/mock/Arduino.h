#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

class String : public std::string {
public:
    using std::string::string;
    String(const std::string &value) : std::string(value) {}
    bool endsWith(const char *tail) const
    {
        const size_t length = std::strlen(tail);
        return size() >= length && !compare(size() - length, length, tail);
    }
    bool startsWith(const char *head) const { return !compare(0, std::strlen(head), head); }
    String substring(size_t from, size_t to) const { return substr(from, to - from); }
    size_t lastIndexOf(const char *text) const { return rfind(text); }
};
#define PSTR(text) text
