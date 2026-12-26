#pragma once

#include <cstdint>
#include <type_traits>

namespace fw::settings {

// The caller serializes all methods with an external mutex. T must contain
// self-contained value data. A claimed snapshot may be read outside the mutex
// until complete().
template <typename T>
class SaveSlot {
    static_assert(std::is_trivially_copyable<T>::value, "Save snapshot must be a value type");

public:
    using Ticket = uint64_t;

    SaveSlot() = default;
    SaveSlot(const SaveSlot &) = delete;
    SaveSlot &operator=(const SaveSlot &) = delete;

    // Zero means the request was rejected.
    Ticket submit(const T &value)
    {
        if (state_ != State::Idle)
            return 0;
        snapshot_ = value;
        if (++ticket_ == 0)
            ++ticket_;
        state_ = State::Pending;
        return ticket_;
    }

    const T *claim(Ticket &ticket)
    {
        ticket = 0;
        if (state_ != State::Pending)
            return nullptr;
        state_ = State::Claimed;
        ticket = ticket_;
        return &snapshot_;
    }

    bool complete(Ticket ticket, bool saved)
    {
        if (state_ != State::Claimed || ticket != ticket_)
            return false;
        saved_ = saved;
        state_ = State::Completed;
        return true;
    }

    // Keep the slot occupied until the requester receives its result.
    // A false return leaves saved unchanged.
    bool collect(Ticket ticket, bool &saved)
    {
        if (state_ != State::Completed || ticket != ticket_)
            return false;
        saved = saved_;
        state_ = State::Idle;
        return true;
    }

    // Cancellation is terminal only before the worker claims the request.
    bool cancel(Ticket ticket)
    {
        if (state_ != State::Pending || ticket != ticket_)
            return false;
        state_ = State::Idle;
        return true;
    }

    // Reload owns the snapshot outside the mutex until endReload(). A normal
    // resume() cannot release this reservation while the backend is using it.
    T *beginReload(const T &current)
    {
        if (state_ != State::Idle)
            return nullptr;
        snapshot_ = current;
        state_ = State::Reloading;
        return &snapshot_;
    }

    bool endReload()
    {
        if (state_ != State::Reloading)
            return false;
        state_ = State::Idle;
        return true;
    }

    bool pauseIfIdle()
    {
        if (state_ != State::Idle)
            return false;
        state_ = State::Paused;
        return true;
    }

    bool resume()
    {
        if (state_ != State::Paused)
            return false;
        state_ = State::Idle;
        return true;
    }

private:
    enum class State : uint8_t { Idle, Pending, Claimed, Completed, Paused, Reloading };

    T snapshot_{};
    Ticket ticket_ = 0;
    State state_ = State::Idle;
    bool saved_ = false;
};

} // namespace fw::settings
