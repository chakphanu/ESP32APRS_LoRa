#include "main.h"
#pragma once

#include <Arduino.h>
#include <memory>
#include <string_view>
#include "config.h"

typedef struct
{
	time_t time;
	int8_t ack;
    bool rxtx; // true=rx,false=tx
    bool encrypted; // How it was sent. A repeat goes out the same way.
	uint8_t type;
	uint16_t msgID; // Ours. Of a received message the leading digits, for display.
	char number[6]; // Received: the number as its sender wrote it, or empty.
	char callsign[10];
	size_t length;
	char *text;	
} msgType;

// The live table is never reordered for display. All row text in the
// snapshot belongs to the snapshot, including while the client is slow.
struct MessageHistorySnapshot
{
    std::unique_ptr<msgType[]> rows;
    std::unique_ptr<char[]> text;
    size_t count = 0;
    size_t textBytes = 0;
};

bool snapshotMessages(MessageHistorySnapshot &out);
// Changes with every change of the table.
uint32_t messageHistoryVersion();
// Longest text a message may have, as the chat page accepts it.
constexpr size_t messageTextMax = 255;

// Add or renew a message of ours.
int pkgMsgUpdate(const char *call, std::string_view text, uint16_t msg_id, int8_t ack, bool encrypted = false);
namespace fw::messages {
enum class SendResult { Queued, Invalid, Unavailable };
SendResult queueMessage(const char *toCall, const char *message, bool encrypt);
} // namespace fw::messages

// Success means the TX queue has taken its own copy.
inline bool sendAPRSMessage(const char *toCall, const char *message, bool encrypt)
{
    return fw::messages::queueMessage(toCall, message, encrypt) == fw::messages::SendResult::Queued;
}
inline bool sendAPRSMessage(const String &toCall, const String &message, bool encrypt)
{
    return sendAPRSMessage(toCall.c_str(), message.c_str(), encrypt);
}
// Without a number: no ACK, no retry and no entry in the history.
void sendAPRSMessageOnce(const char *toCall, const char *message);
void handleIncomingAPRS(const char *line);
void sendAPRSMessageRetry();
