/**
 * @file NuStream.cpp
 * @author Ángel Fernández Pineda. Madrid. Spain.
 * @date 2023-12-24
 * @brief Communications stream based on the Nordic UART Service
 *
 * @copyright Creative Commons Attribution 4.0 International (CC BY 4.0)
 *
 */

#include "NuStream.hpp"
#include <chrono>
#include <utility>

//-----------------------------------------------------------------------------
// GATT server events
//-----------------------------------------------------------------------------

uint32_t NordicUARTStream::inputSession(bool *afterGap)
{
    const std::lock_guard<std::mutex> lock(inputMutex);
    if (afterGap)
        *afterGap = gap;
    return session;
}

void NordicUARTStream::dropInputLocked()
{
    ++session;
    gap = true;
    unreadByteCount = 0;
    changed.notify_all();
}

void NordicUARTStream::onSubscribe(size_t)
{
    const std::lock_guard<std::mutex> lock(inputMutex);
    disconnected = false;
}

void NordicUARTStream::onUnsubscribe(size_t subscriberCount)
{
    if (subscriberCount)
        return;
    {
        const std::lock_guard<std::mutex> lock(inputMutex);
        ++session;
        unreadByteCount = 0;
        gap = false;
        disconnected = true;
    }
    changed.notify_all();
}

void NordicUARTStream::onWrite(NimBLECharacteristic *characteristic, NimBLEConnInfo &)
{
    const size_t length = characteristic->getLength();
    if (!length)
        return;

    // The NimBLE host serializes writers. Wait for the previous packet before
    // allocating its replacement. Only the callback touches the characteristic.
    std::unique_lock<std::mutex> lock(inputMutex);
    const uint32_t writer = session;
    // The same host task also delivers disconnects. Never block it forever
    // if the reader stopped. Discard both fragments and invalidate the parser.
    if (!changed.wait_for(lock, std::chrono::seconds(1),
                          [&] { return !unreadByteCount || session != writer; }))
    {
        dropInputLocked();
        return;
    }
    if (session != writer)
        return;
    lock.unlock();
    auto packet = characteristic->getValue();
    lock.lock();
    if (session != writer)
        return;
    if (!packet.data() || packet.size() != length)
    {
        dropInputLocked();
        return;
    }
    incomingPacket = std::move(packet);
    unreadByteCount = length;
    disconnected = false;
    lock.unlock();
    changed.notify_all();
}

size_t NordicUARTStream::readBytes(uint8_t *buffer, size_t size)
{
    std::unique_lock<std::mutex> lock(inputMutex);
    const uint32_t reader = session;
    const auto ready = [&] { return unreadByteCount || disconnected || session != reader; };
    size_t total = 0;
    while (total < size)
    {
        if (_timeout == ULONG_MAX)
            changed.wait(lock, ready);
        else if (!changed.wait_for(lock, std::chrono::milliseconds(_timeout), ready))
            break;
        if (disconnected || session != reader)
            break;
        const size_t left = size - total;
        const size_t count = unreadByteCount < left ? unreadByteCount : left;
        memcpy(buffer + total, incomingPacket.data() + incomingPacket.size() - unreadByteCount, count);
        unreadByteCount -= count;
        total += count;
        if (!unreadByteCount)
            changed.notify_all();
    }
    return total;
}

int NordicUARTStream::available()
{
    const std::lock_guard<std::mutex> lock(inputMutex);
    return unreadByteCount;
}

int NordicUARTStream::peek()
{
    const std::lock_guard<std::mutex> lock(inputMutex);
    return unreadByteCount ? incomingPacket.data()[incomingPacket.size() - unreadByteCount] : -1;
}

int NordicUARTStream::read()
{
    const std::lock_guard<std::mutex> lock(inputMutex);
    return readLocked();
}

int NordicUARTStream::readForSession(uint32_t expected)
{
    const std::lock_guard<std::mutex> lock(inputMutex);
    return session == expected ? readLocked() : -1;
}

int NordicUARTStream::readLocked()
{
    if (!unreadByteCount)
        return -1;
    const int result = incomingPacket.data()[incomingPacket.size() - unreadByteCount];
    if (!--unreadByteCount)
        changed.notify_all();
    return result;
}
