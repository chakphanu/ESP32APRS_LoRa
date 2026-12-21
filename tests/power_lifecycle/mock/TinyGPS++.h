#pragma once
struct FakeGPS
{
    struct { double speed = 0; double kmph() const { return speed; } } speed;
};
extern FakeGPS gps;
