#pragma once
#include <cstddef>
class cbuf
{
public:
    explicit cbuf(size_t) {}
    size_t available() const { return 0; }
    size_t room() const { return 0; }
    size_t size() const { return 0; }
    size_t resizeAdd(size_t) { return 0; }
    size_t read(char *, size_t) { return 0; }
    size_t write(const char *, size_t size) { return size; }
};
