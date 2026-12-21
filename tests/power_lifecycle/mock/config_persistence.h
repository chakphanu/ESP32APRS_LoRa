#pragma once
namespace fw::settings {
void service();
void pauseForShutdown();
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
