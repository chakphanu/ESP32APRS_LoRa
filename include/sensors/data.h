#pragma once

#include <stdint.h>

#define SENSOR_NUMBER   10

typedef struct SensorData_Struct
{
    bool visable;
    double sample;      //Value of sample
    double average;     //Value of average
    double sum;
    uint16_t counter;
    unsigned long int timeSample;
    unsigned long int timeAvg;
    unsigned long int timeTick;
} SensorData;
