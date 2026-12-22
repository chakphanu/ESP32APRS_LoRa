#pragma once
struct Flash
{
    unsigned totalBytes() { return 4294967295U; }
    unsigned usedBytes() { return 4294967295U; }
};
inline Flash LITTLEFS;
