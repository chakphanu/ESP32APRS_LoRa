#pragma once
struct Flash
{
    unsigned totalBytes();
    unsigned usedBytes();
};
inline Flash LITTLEFS;
