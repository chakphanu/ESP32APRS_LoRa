#pragma once

#include <cassert>

namespace fw::settings {

inline bool editLocked = false;
inline bool editAvailable = true;
inline unsigned editAcquisitions = 0;

class Edit
{
public:
    Edit() : locked_(editAvailable)
    {
        assert(!editLocked);
        if (locked_)
        {
            editLocked = true;
            ++editAcquisitions;
        }
    }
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

class Read
{
public:
    explicit operator bool() const { return editAvailable; }
};

bool save();

} // namespace fw::settings
