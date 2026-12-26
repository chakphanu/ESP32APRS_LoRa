#pragma once

#include <cassert>

namespace fw::settings {

inline bool editLocked = false;
inline bool editAvailable = true;
inline unsigned editAcquisitions = 0;

class Edit
{
public:
    Edit() : Edit(editAcquisitions) {}

private:
    friend class Read;
    explicit Edit(unsigned &acquisitions) : locked_(editAvailable)
    {
        assert(!editLocked);
        if (locked_)
        {
            editLocked = true;
            ++acquisitions;
        }
    }

public:
    ~Edit() { unlock(); }
    Edit(const Edit &) = delete;
    Edit &operator=(const Edit &) = delete;
    explicit operator bool() const { return locked_; }
    void unlock()
    {
        if (locked_)
        {
            assert(editLocked);
            editLocked = false;
            locked_ = false;
        }
    }

private:
    bool locked_;
};

inline unsigned readAcquisitions = 0;

class Read
{
public:
    enum class Mode { Try, Wait };
    explicit Read(Mode mode) { assert(mode == Mode::Wait); }
    explicit operator bool() const { return static_cast<bool>(lock_); }
    void unlock() { lock_.unlock(); }

private:
    Edit lock_{readAcquisitions};
};

bool save();

} // namespace fw::settings
