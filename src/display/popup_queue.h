#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace fw::display {

// Popups that wait for the panel, oldest first. Has no lock of its own. The one that is
// drawn stays in until its drawing went through. It has a ticket, because a newer popup
// may take its place meanwhile: remove() then leaves that one alone.
template <class Item, size_t capacity>
class PopupQueue
{
public:
    // The ticket of the oldest one, or 0 if there is none.
    uint32_t peek(Item &item) const
    {
        if (count)
            item = entries[0].item;
        return count ? entries[0].ticket : 0;
    }

    void remove(uint32_t ticket)
    {
        for (size_t i = 0; i < count; ++i)
            if (entries[i].ticket == ticket)
                return erase(i);
    }

    // Take out the oldest one for which this is true.
    template <class Which>
    bool dropOldest(Which which)
    {
        for (size_t i = 0; i < count; ++i)
            if (which(entries[i].item))
                return erase(i), true;
        return false;
    }

    bool push(const Item &item)
    {
        if (count == capacity)
            return false;
        if (!++last)
            ++last; // 0 means none.
        entries[count++] = {last, item};
        return true;
    }

private:
    struct Entry
    {
        uint32_t ticket;
        Item item;
    };

    void erase(size_t index)
    {
        std::copy(entries + index + 1, entries + count, entries + index);
        --count;
    }

    Entry entries[capacity] = {};
    size_t count = 0;
    uint32_t last = 0;
};

} // namespace fw::display
