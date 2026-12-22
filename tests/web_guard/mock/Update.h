#pragma once
#include <Arduino.h>
struct UpdateMock
{
    bool running = false, room = true, broken = false;
    String image;
    unsigned aborted = 0;
    bool begin(size_t size)
    {
        assert(size == 0x1df000);
        if (running || !room)
            return false;
        image.clear();
        return running = true;
    }
    size_t write(const uint8_t *data, size_t size)
    {
        assert(running);
        image.append(reinterpret_cast<const char *>(data), size);
        return size;
    }
    bool hasError() const { return broken; }
    bool end(bool) { running = false; return !broken; }
    void abort() { assert(running); running = false; ++aborted; }
    const char *errorString() { return "Bad file"; }
};
inline UpdateMock Update;
