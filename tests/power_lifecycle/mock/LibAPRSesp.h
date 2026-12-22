#pragma once
#include <cstdint>
enum class RadioRest : uint8_t { None, Hold, Asleep };
enum class RestAnswer : uint8_t { Resting, OnAir, Receiving, Busy };
RestAnswer APRS_rest(RadioRest level, bool *began = nullptr);
void APRS_resume();
bool APRS_radioResting();
bool APRS_radioInUse();
uint64_t APRS_wakePins();
bool APRS_poll();

class RadioRestoreGuard
{
public:
    RadioRestoreGuard();
    ~RadioRestoreGuard();
    RadioRestoreGuard(const RadioRestoreGuard &) = delete;
    RadioRestoreGuard &operator=(const RadioRestoreGuard &) = delete;
    explicit operator bool() const { return locked_; }
private:
    bool locked_ = false;
};
