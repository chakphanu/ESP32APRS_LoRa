#pragma once

#include "message.h"
#include "message_text.h"

namespace fw::messages {
uint16_t nextId();
// The first attempt can receive an ACK before the queue call returns.
// Until then the row is neither visible as sent nor eligible for retries.
constexpr int8_t awaitingQueue = -3;
constexpr int8_t sentAck = -2, receivedAck = -1, failedAck = 0;
void finishEnqueue(int index, uint16_t id, bool queued, int8_t retries);
// Add a received message, or renew it if this is a repeat of it.
int storeReceived(const char *call, const Incoming &message, std::string_view text);
int acknowledge(const char *call, uint16_t id);
// The addressee refused the message: it has failed, unless an ACK came first.
int reject(const char *call, uint16_t id);

// A retry is formatted without holding the queue mutex. Recheck its identity
// before claiming the attempt so a concurrent ACK or eviction can cancel it.
struct Retry
{
    char text[messageTextMax + 1];
    char callsign[10];
    uint16_t id;
    int8_t remaining;
    bool encrypted;
    time_t timestamp;
};

bool readNextRetry(int &index, time_t now, uint16_t interval, Retry &out);
// An attempt that cannot be sent is the last one: the message counts as failed.
bool claimRetry(int index, time_t now, uint16_t interval, const Retry &retry, bool sendable = true);
} // namespace fw::messages
