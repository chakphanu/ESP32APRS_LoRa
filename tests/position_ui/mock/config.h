#pragma once

// Only the fields that src/position/ui.cpp reads.
struct Configuration
{
    float igate_lat;
    float igate_lon;
};

extern Configuration config;
