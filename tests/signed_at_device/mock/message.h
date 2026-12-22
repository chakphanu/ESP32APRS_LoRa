#pragma once
bool sendAPRSMessage(const char *toCall, const char *message, bool encrypt);
void sendAPRSMessageOnce(const char *toCall, const char *message);
