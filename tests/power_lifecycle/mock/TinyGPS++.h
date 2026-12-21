#pragma once
struct FakeGPS
{
    struct { int count = 0; int value() const { return count; } } satellites;
    struct { double dilution = 0; double hdop() const { return dilution; } } hdop;
    struct { double speed = 0; double kmph() const { return speed; } } speed;
};
extern FakeGPS gps;
