#pragma once
struct FilesMock
{
    unsigned long usedBytes() const;
    unsigned long totalBytes() const;
};
inline FilesMock LITTLEFS;
