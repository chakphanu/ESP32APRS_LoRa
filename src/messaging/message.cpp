#include <Arduino.h>
#include "message.h"
#include "message_cipher.h"
#include "message_text.h"
#include "history.h"
#include "signed_at.h"
#include "app/statistics.h"
#include "aprs/station.h"
#include "aprs/tx.h"

RTC_DATA_ATTR uint16_t msgID = 0;

msgType *msgQueue;

using fw::aprs::LineWriter;

namespace {

// Append the text as the settings ask for it. A text that cannot be encrypted
// fails the line: it is never sent in the clear instead.
void appendText(LineWriter &line, std::string_view text, bool encrypt, uint16_t id)
{
    if (!encrypt)
    {
        line.append(text);
        return;
    }
    fw::messages::MessageKey key;
    const size_t length = line.ok() && fw::messages::parseKey(config.msg_key, key)
                              ? fw::messages::encryptText(text, key, config.msg_mycall, id, line.tail(), line.space())
                              : 0;
    if (length)
        line.advance(length);
    else
        line.fail();
}

size_t formatMessage(std::string_view addressee, std::string_view text, bool encrypt, uint16_t id,
                     char *out, size_t capacity)
{
    LineWriter line(out, capacity);
    fw::messages::appendAddressee(line, fw::aprs::messageRoute(), addressee);
    appendText(line, text, encrypt, id);
    line.format("{%u", unsigned(id));
    return line.length();
}

bool queueLine(const char *line, size_t length)
{
    if (length && pkgTxPush(line, length, 0, fw::aprs::messageChannels()))
        return true;
    ++status.dropCount;
    return false;
}

void sendAck(std::string_view addressee, std::string_view number)
{
    char line[sizeof(txQueueType::Info)];
    LineWriter ack(line, sizeof(line));
    fw::messages::appendAddressee(ack, fw::aprs::messageRoute(), addressee);
    ack.append("ack").append(number);
    if (queueLine(line, ack.length()))
        log_d("Send APRS ACK TNC2: %s", line);
}

} // namespace

fw::messages::SendResult fw::messages::queueMessage(const char *toCall, const char *message, bool encrypt)
{
    const uint16_t id = nextId();
    if (!*toCall || !*message)
        return SendResult::Invalid;
    char line[sizeof(txQueueType::Info)];
    const size_t length = formatMessage(toCall, message, encrypt, id, line, sizeof(line));
    // In the clear '{' would start the number, so the ACK would not match. The
    // other two are reserved as well. Encrypted text goes out as base64.
    const bool reserved = !encrypt && strpbrk(message, "{|~");
    if (!length || reserved || strlen(message) > messageTextMax)
    {
        // Nothing can go out, now or on a retry: list the message as failed.
        pkgMsgUpdate(toCall, message, id, failedAck);
        ++status.dropCount;
        log_w("Message to %s does not fit a line, has a reserved character or cannot be encrypted", toCall);
        return SendResult::Invalid;
    }
    // Publish history before enqueueing so an immediate ACK can find it.
    const int8_t retries = config.msg_retry;
    const int index = pkgMsgUpdate(toCall, message, id, awaitingQueue, encrypt);
    if (index < 0)
    {
        ++status.dropCount;
        return SendResult::Unavailable;
    }
    const bool queued = queueLine(line, length);
    finishEnqueue(index, id, queued, retries);
    if (!queued)
        return SendResult::Unavailable;
    log_d("Send APRS Message to %s msgID %d TNC2: %s", toCall, id, line);
    return SendResult::Queued;
}

void sendAPRSMessageOnce(const char *toCall, const char *message)
{
    char line[sizeof(txQueueType::Info)];
    LineWriter once(line, sizeof(line));
    fw::messages::appendAddressee(once, fw::aprs::messageRoute(), toCall);
    once.append(message);
    queueLine(line, once.length());
}

void sendAPRSMessageRetry()
{
    const time_t timeStamp = time(NULL);
    const uint16_t interval = config.msg_interval;
    fw::messages::Retry retry;
    for (int i = 0; i < PKGLISTSIZE; i++)
    {
        if (!fw::messages::readNextRetry(i, timeStamp, interval, retry))
            continue;
        char line[sizeof(txQueueType::Info)];
        const size_t length = formatMessage(retry.callsign, retry.text, retry.encrypted, retry.id, line, sizeof(line));
        const uint8_t channels = fw::aprs::messageChannels();
        if (!fw::messages::retryIsCurrent(i, timeStamp, interval, retry))
            continue;
        using fw::messages::RetryResult;
        const bool queued = length && channels && pkgTxPush(line, length, 0, channels);
        // Only backpressure on an enabled route preserves the retry. With
        // no route, keep aging out the message on its existing schedule.
        const RetryResult result = !length ? RetryResult::Unsendable
                                   : queued || !channels ? RetryResult::Consumed : RetryResult::Deferred;
        fw::messages::finishRetry(i, timeStamp, retry, result);
        if (!queued)
        {
            ++status.dropCount;
            continue;
        }
        log_d("Retry APRS Message msgQueue[%i] to %s msgID %d ack left %i TNC2: %s",
              i, retry.callsign, retry.id, retry.remaining - 1, line);
    }
}

void handleIncomingAPRS(const char *line)
{
    fw::messages::Incoming message;
    if (!config.msg_enable || !fw::messages::parseMessage(line, message))
        return;
    log_d("Message from %.*s to %.*s : %.*s", int(message.from.size()), message.from.data(),
          int(message.to.size()), message.to.data(), int(message.text.size()), message.text.data());

    if (!message.isTo(config.msg_mycall))
        return;
    const auto taken = fw::signed_at::offer(message.from, message.text, fw::messages::messageNumber(message.number));
    if (taken == fw::signed_at::Receiver::Taken::Yes && !message.number.empty())
        sendAck(message.from, message.number);
    if (taken != fw::signed_at::Receiver::Taken::Chat)
        return;

    char from[sizeof(msgType::callsign)];
    LineWriter(from, sizeof(from)).append(message.from.substr(0, sizeof(from) - 1));
    if (message.ack || message.rejected)
    {
        // A longer call cannot be in the table, and its start is another station.
        const auto finish = message.ack ? fw::messages::acknowledge : fw::messages::reject;
        uint16_t id = 0;
        const bool ours = message.from.size() < sizeof(from) && fw::messages::ownId(message.number, id);
        const int i = ours ? finish(from, id) : -1;
        log_d("Message %s from %s msgNo %.*s msgQueue %i", message.ack ? "ACK" : "REJ", from,
              int(message.number.size()), message.number.data(), i);
        (void)i;
    }
    else
    {
        char decrypted[256];
        std::string_view text = message.text;
        if (config.msg_encrypt)
        {
            fw::messages::MessageKey key;
            const size_t length = fw::messages::parseKey(config.msg_key, key)
                                      ? fw::messages::decryptText(text, key, message.from, message.id(),
                                                                  decrypted, sizeof(decrypted))
                                      : 0;
            text = std::string_view(decrypted, strnlen(decrypted, length));
        }
        text = fw::messages::trim(text);
        if (text.empty())
            return;
        // Only acknowledge a message that the receiver can actually show.
        if (fw::messages::storeReceived(from, message, text) < 0)
        {
            ++status.dropCount;
            return;
        }
        if (!message.number.empty())
            sendAck(message.from, message.number);
        // Chat never runs as a command. offer() has taken those that may run.
    }
}
