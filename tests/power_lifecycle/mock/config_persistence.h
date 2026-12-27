#pragma once
namespace fw::settings {
inline bool savesLocked() { return false; }
inline void dropOwedSave() {}
void service();
bool editsAvailable();
void pauseForShutdown();
bool resume();
class Read
{
    bool held;
public:
    Read();
    ~Read();
    explicit operator bool() const { return held; }
    Read(const Read &) = delete;
};
class Pause
{
    bool held;
public:
    Pause();
    ~Pause();
    explicit operator bool() const { return held; }
    Pause(const Pause &) = delete;
};
}
