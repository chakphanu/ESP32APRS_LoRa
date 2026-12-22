#pragma once

#include "app/task_mutex.h"
#include "web/live.h"
#include <atomic>
#include <cstring>
#include <memory>
#include <new>
#include <utility>

namespace fw::web {

// Texts on the way to the task of the web server. No lock is held while a text is
// copied to the heap, sent or freed.
class LiveQueue
{
public:
    struct Text
    {
        std::unique_ptr<char[]> bytes;
        size_t length = 0;
    };
    static constexpr unsigned packets = 8;
    static constexpr size_t nmeaRoom = 4096; // half a second at 57600 bit/s

    bool watched(Live kind) const { return watchers_[index(kind)] != 0; }

    // Only the task of the web server counts the clients.
    void join(Live kind) { ++watchers_[index(kind)]; }
    void leave(Live kind)
    {
        Text old[packets];
        std::lock_guard<TaskMutex> guard(mutex_);
        if (--watchers_[index(kind)])
            return;
        // The next client must not get what the last one missed.
        if (kind != Live::Packet)
            old[0] = std::exchange(single(kind), {});
        else
            for (Text &text : old)
                if (count_)
                    text = oldest();
    }

    void add(Live kind, const char *text, size_t length)
    {
        if (!length || !watched(kind) || (kind == Live::Nmea && append(text, length)))
            return;
        const size_t room = kind == Live::Nmea ? nmeaRoom : length;
        if (length > room)
            return;
        Text next{std::unique_ptr<char[]>(new (std::nothrow) char[room + 1]), length}, old;
        if (!next.bytes)
            return;
        std::memcpy(next.bytes.get(), text, length);
        next.bytes[length] = '\0'; // the event streams take a C string
        std::lock_guard<TaskMutex> guard(mutex_);
        if (!watched(kind))
            old = std::move(next);
        else if (kind != Live::Packet)
            old = std::exchange(single(kind), std::move(next));
        else
        {
            if (count_ == packets)
                old = oldest();
            packets_[(first_ + count_++) % packets] = std::move(next);
        }
    }

    bool take(Live &kind, Text &out)
    {
        Text next;
        {
            std::lock_guard<TaskMutex> guard(mutex_);
            if (count_)
            {
                kind = Live::Packet;
                next = oldest();
            }
            else
                for (const Live one : {Live::Nmea, Live::Heard, Live::Chat})
                    if (single(one).bytes)
                    {
                        kind = one;
                        next = std::exchange(single(one), {});
                        break;
                    }
        }
        out = std::move(next);
        return bool(out.bytes);
    }

private:
    static unsigned index(Live kind) { return static_cast<unsigned>(kind); }
    Text &single(Live kind) { return singles_[index(kind) - 1]; }
    Text oldest()
    {
        Text text = std::exchange(packets_[first_], {});
        first_ = (first_ + 1) % packets;
        --count_;
        return text;
    }
    // The lines of the receiver go out together. A line that does not fit is lost.
    bool append(const char *text, size_t length)
    {
        std::lock_guard<TaskMutex> guard(mutex_);
        Text &lines = single(Live::Nmea);
        if (!lines.bytes)
            return false;
        if (length <= nmeaRoom - lines.length)
        {
            std::memcpy(lines.bytes.get() + lines.length, text, length);
            lines.length += length;
        }
        return true;
    }

    TaskMutex mutex_;
    std::atomic<unsigned> watchers_[4] = {};
    Text packets_[packets], singles_[3];
    unsigned first_ = 0, count_ = 0;
};

} // namespace fw::web
