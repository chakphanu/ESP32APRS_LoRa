#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace fw::network {

// Ring of MQTT messages waiting for the owner of the client. No lock and no
// I/O: the user serializes all calls. A slot belongs to its producer during
// push() and to the consumer from front() until pop() or clear(), so the
// consumer may read it without the lock.
template <size_t Slots, size_t Longest> // Longest topic and payload together.
class PublishQueue
{
public:
    static constexpr size_t slots = Slots;

    class Message
    {
        friend class PublishQueue;
        uint16_t topicLength_, length_;
        char text_[Longest + 1]; // Topic, NUL, payload without a NUL.

    public:
        const char *topic() const { return text_; }
        const uint8_t *payload() const { return reinterpret_cast<const uint8_t *>(text_) + topicLength_ + 1; }
        uint16_t length() const { return length_; }
    };

    // False if the message is too long or no slot is free.
    bool push(std::string_view topic, std::string_view payload)
    {
        if (topic.size() > Longest || payload.size() > Longest - topic.size() || count_ == Slots)
            return false;
        Message &slot = slots_[(first_ + count_) % Slots];
        slot.topicLength_ = topic.size();
        slot.length_ = payload.size();
        memcpy(slot.text_, topic.data(), topic.size());
        slot.text_[topic.size()] = 0;
        memcpy(slot.text_ + topic.size() + 1, payload.data(), payload.size());
        ++count_;
        return true;
    }

    const Message *front() const { return count_ ? &slots_[first_] : nullptr; }

    void pop()
    {
        if (!count_)
            return;
        first_ = (first_ + 1) % Slots;
        --count_;
    }

    void clear() { count_ = 0; }
    size_t size() const { return count_; }

private:
    Message slots_[Slots]{};
    size_t first_ = 0, count_ = 0;
};

} // namespace fw::network
