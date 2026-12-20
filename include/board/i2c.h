#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Shared I2C bus locks created by the application.
extern SemaphoreHandle_t i2c0_mutex;
extern SemaphoreHandle_t i2c1_mutex;

void initPrimaryI2c();
void initSecondaryI2c();
