#pragma once
struct TinyGPSPlus
{
    struct
    {
        bool isValid() const { return true; }
        bool isUpdated() const { return true; }
    } location;
};
extern TinyGPSPlus gps;
