#pragma once
struct FakeGPS
{
    struct { int value() const { return 0; } } satellites;
    struct { double hdop() const { return 0; } } hdop;
    struct { double kmph() const { return 0; } } speed;
};
extern FakeGPS gps;
