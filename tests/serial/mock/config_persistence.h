#pragma once

namespace fw::settings {
class Read
{
public:
    Read();
    ~Read();
    explicit operator bool() const { return held; }
    Read(const Read &) = delete;
    Read &operator=(const Read &) = delete;
private:
    bool held;
};
} // namespace fw::settings
