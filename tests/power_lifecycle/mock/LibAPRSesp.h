#pragma once
void radioSleep();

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
