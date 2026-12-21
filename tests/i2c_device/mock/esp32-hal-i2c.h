#pragma once
#include <cstddef>
#include <cstdint>

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_FAIL = -1;
constexpr esp_err_t ESP_ERR_TIMEOUT = 0x107;
bool i2cIsInit(uint8_t controller);
esp_err_t i2cWrite(uint8_t controller, uint16_t address, const uint8_t *data,
                   size_t size, uint32_t timeoutMs);
esp_err_t i2cRead(uint8_t controller, uint16_t address, uint8_t *data,
                  size_t size, uint32_t timeoutMs, size_t *readCount);
esp_err_t i2cWriteReadNonStop(uint8_t controller, uint16_t address,
                              const uint8_t *writeData, size_t writeSize,
                              uint8_t *readData, size_t readSize,
                              uint32_t timeoutMs, size_t *readCount);
