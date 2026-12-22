#pragma once
#include <WiFi.h>
#define UPDATE_SIZE_UNKNOWN 0xFFFFFFFF
struct UpdateMock
{
    std::string image;
    size_t size = 0;
    bool room = true, good = true;
    bool begin(size_t wanted)
    {
        image.clear();
        size = wanted;
        return room;
    }
    size_t write(const uint8_t *data, size_t count)
    {
        image.append(reinterpret_cast<const char *>(data), count);
        return count;
    }
    bool hasError() const { return false; }
    void abort() { image = "aborted"; }
    bool end(bool) { return good; }
    const char *errorString() { return room ? "Bad file" : "No room"; }
};
inline UpdateMock Update;
