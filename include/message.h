#include "main.h"
#ifndef MESSAGE_H
#define MESSAGE_H

#include <Arduino.h>
#include <memory>
#include <mbedtls/aes.h>
#include <mbedtls/base64.h>
#include <esp_system.h>
#include "config.h"

typedef struct
{
	time_t time;
	int8_t ack;
    bool rxtx; // true=rx,false=tx
	uint8_t type;
	uint16_t msgID;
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
int pkgMsgUpdate(const char *call,const char *raw, uint16_t msg_id, int8_t ack, bool rxtx=false);
String aesEncryptBase64WithIV(const String &plain, const uint8_t key[16], uint16_t msgID);
String aesDecryptBase64WithIV(const String &b64, const uint8_t key[16], const char* callsign, uint16_t msgID);
void sendAPRSMessage(const String &toCall, const String &message, bool encrypt);
void handleIncomingAPRS(const String& line);
void sendAPRSMessageRetry();
// void processMessage(const char* message);
// void sendMessage(const char* message);

#endif // MESSAGE_H