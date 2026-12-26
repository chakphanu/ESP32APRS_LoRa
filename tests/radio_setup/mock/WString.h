#pragma once
#include <string>

// What the AT commands of the radio use.
class String : public std::string
{
public:
    bool endsWith(const char *suffix) const
    {
        const size_t n = std::char_traits<char>::length(suffix);
        return n <= size() && compare(size() - n, n, suffix) == 0;
    }
    void remove(size_t from) { erase(from); }
    String(const char *text) : std::string(text) {}
    template <typename T> explicit String(T value, unsigned = 0) : std::string(std::to_string(value)) {}
};
inline long constrain(long value, long low, long high) { return value < low ? low : value > high ? high : value; }
