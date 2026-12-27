#pragma once
namespace fs {
struct LITTLEFSFS
{
    bool mounted = true;
    bool formatWorks = true;
    unsigned formatAttempts = 0;
    bool begin(bool format, const char *, unsigned, const char *)
    {
        if (format)
        {
            ++formatAttempts;
            mounted = formatWorks;
        }
        return mounted;
    }
};
} // namespace fs
