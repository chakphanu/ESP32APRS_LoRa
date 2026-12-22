#pragma once
void radioSleep();
bool APRS_poll();
// No test here asks for a new setup: tests/radio_setup does.
struct Settings;
inline bool APRS_init(Settings *) { return true; }
inline constexpr bool ax25_stateTx = false;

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
