#pragma once
struct FilesMock
{
    unsigned long usedBytes() const { return 65536; }
    unsigned long totalBytes() const { return 131072; }
};
inline FilesMock LITTLEFS;
