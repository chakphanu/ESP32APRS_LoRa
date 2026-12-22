#include "chat.h"
#include "message.h"
#include "messaging/message_cipher.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>

namespace fw::web {

// The reason why a message cannot be sent, or nullptr after it was handed over.
static const char *send(const String &addressee, const String &message)
{
    constexpr size_t longestCall = 9; // "HS5TQA-15"
    static const char tooLong[] = "Not sent: the message is too long.";
    if (!addressee.length() || !message.length())
        return "Not sent: enter a call sign and a message.";
    if (addressee.length() > longestCall)
        return "Not sent: the call sign has more than 9 characters.";
    if (message.length() > messageTextMax)
        return tooLong;
    const bool encrypt = config.msg_encrypt;
    fw::messages::MessageKey key;
    // Try all the same: the chat lists a message that failed.
    if (sendAPRSMessage(addressee, message, encrypt))
        return nullptr;
    if (!encrypt && strpbrk(message.c_str(), "{|~"))
        return "Not sent: a message cannot contain {, | or ~ without encryption.";
    if (encrypt && !fw::messages::parseKey(config.msg_key, key))
        return "Not sent: the encryption key needs 32 characters.";
    return tooLong;
}

void sendChat(AsyncWebServerRequest *request)
{
    const char *reason = send(request->arg("toCall"), request->arg("msg"));
    request->send(reason ? 422 : 200, "text/plain", reason ? reason : "Send completed");
}

} // namespace fw::web
