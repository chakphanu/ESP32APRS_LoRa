#pragma once

#include <utility>

namespace fw::storage {

// A format of the internal flash unmounts it and frees its file descriptors. So it runs only
// while nobody has a file or a directory of it open or is in a call of the volume. Nobody
// waits here: who is refused does without. The SD card is not affected.

// Of who uses the volume, for as long as the use lasts. Many at a time.
class FlashUse
{
public:
    // False during a format. With wanted false it takes nothing, and is false too.
    explicit FlashUse(bool wanted = true);
    FlashUse(FlashUse &&other) noexcept : held_(std::exchange(other.held_, false)) {}
    FlashUse &operator=(FlashUse &&) = delete;
    ~FlashUse();
    explicit operator bool() const { return held_; }

private:
    bool held_;
};

// Of the format, alone. One made without take() holds nothing.
class FlashClaim
{
public:
    FlashClaim() = default;
    static FlashClaim take(); // False while the volume is in use or claimed.
    FlashClaim(FlashClaim &&other) noexcept : held_(std::exchange(other.held_, false)) {}
    FlashClaim &operator=(FlashClaim &&other) noexcept
    {
        if (this != &other)
        {
            release();
            held_ = std::exchange(other.held_, false);
        }
        return *this;
    }
    ~FlashClaim() { release(); }
    void release();
    explicit operator bool() const { return held_; }

private:
    bool held_ = false;
};

bool flashFormats(); // Whether the format has its claim.

} // namespace fw::storage
