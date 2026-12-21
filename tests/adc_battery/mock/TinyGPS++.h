#pragma once
struct TinyGPSPlus
{
    struct
    {
        int value() const { return 5; }
    } satellites;
    struct
    {
        bool isValid() const { return true; }
        bool isUpdated() const { return true; }
    } location;
};
extern TinyGPSPlus gps;
