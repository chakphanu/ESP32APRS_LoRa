#include "history.h"
#include "message_cipher.h"
#include "message_text.h"
#include "aprs/station.h"
#include "app/task_mutex.h"
#include "stdlib_noniso.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <thread>

using namespace fw::messages;
uint16_t msgID = 0;
static msgType slots[PKGLISTSIZE];
msgType *msgQueue = nullptr;
static thread_local int failAfter = -1;

void *operator new[](size_t bytes, const std::nothrow_t &) noexcept
{
    assert(!locked);
    if (failAfter == 0)
    {
        failAfter = -1;
        return nullptr;
    }
    if (failAfter > 0)
        --failAfter;
    return ::operator new[](bytes);
}

extern "C" char *utoa(unsigned int n, char *s, int base)
{
    assert(base == 10);
    sprintf(s, "%u", n);
    return s;
}

extern "C" char *itoa(int n, char *s, int base)
{
    assert(base == 10);
    sprintf(s, "%d", n);
    return s;
}

struct {
    float timeZone = 7;
    bool msg_enable = true, msg_rf = true, msg_inet = true, msg_rf2 = true;
    bool msg_encrypt = false;
    uint8_t msg_retry = 2, msg_path = 5;
    uint16_t msg_interval = 30;
    const char *msg_mycall = "W1AW";
    const char *msg_key = "";
} config;
constexpr int RF_CHANNEL = 1, INET_CHANNEL = 2, RF2_CHANNEL = 4;

static std::string sent;
static unsigned sends;
static bool ackOnSend, ackOnFormat;
static bool queueFull, noChannels;
static const char *path = "WIDE1-1";
static void receiveAck()
{
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :ack1");
}
fw::aprs::Route fw::aprs::messageRoute()
{
    assert(!locked);
    if (ackOnFormat)
        receiveAck();
    return {config.msg_mycall, 0, config.msg_path, path};
}
uint8_t fw::aprs::messageChannels()
{
    if (noChannels)
        return 0;
#ifdef RF2
    return RF_CHANNEL | INET_CHANNEL | RF2_CHANNEL;
#else
    return RF_CHANNEL | INET_CHANNEL;
#endif
}
struct txQueueType { char Info[300]; };
static struct { unsigned dropCount; } status;
static bool pkgTxPush(const char *packet, size_t length, int delay, uint8_t channel)
{
    assert(!locked && !delay);
    if (!channel || queueFull)
        return false;
#ifdef RF2
    assert(channel == 7);
#else
    assert(channel == 3);
#endif
    sent.assign(packet, length);
    ++sends;
    if (ackOnSend)
        receiveAck();
    return true;
}

// Count commands instead of running them. No message may ever reach this.
enum class AtSource { Serial, Bluetooth, Mqtt, Message };
static unsigned commandsRun;
String handleATCommand(const String &, AtSource, size_t)
{
    ++commandsRun;
    return "OK";
}
// A cipher only for this test: "<text" stands for the encrypted text.
bool fw::messages::parseKey(const char *, MessageKey &) { return true; }
size_t fw::messages::encryptText(std::string_view text, const MessageKey &, std::string_view, uint16_t,
                                 char *out, size_t capacity)
{
    return snprintf(out, capacity, "<%.*s", int(text.size()), text.data());
}
size_t fw::messages::decryptText(std::string_view text, const MessageKey &, std::string_view, uint16_t,
                                 char *out, size_t capacity)
{
    out[0] = 0;
    return text[0] == '<' ? snprintf(out, capacity, "%.*s", int(text.size() - 1), text.data() + 1) : 0;
}
// Stands for the signed command core.
namespace fw::signed_at {
struct Receiver { enum class Taken { Chat, Yes, Dropped }; };
static Receiver::Taken nextTaken = Receiver::Taken::Chat;
static std::string offered;
static std::string offeredNumber;
static Receiver::Taken offer(std::string_view sender, std::string_view text, std::string_view number)
{
    offered = std::string(sender) + " " + std::string(text);
    offeredNumber = number;
    return nextTaken;
}
} // namespace fw::signed_at
#include "messages.inc"

static void clearHistory()
{
    for (auto &slot : slots)
    {
        delete[] slot.text;
        slot = {};
    }
    msgID = 0;
}

static Incoming numbered(const char *number)
{
    Incoming message{};
    message.number = number;
    return message;
}

static void checkSnapshots()
{
    MessageHistorySnapshot snapshot;
    assert(!snapshotMessages(snapshot) && pkgMsgUpdate("A", "B", 1, 1) < 0);
    msgQueue = slots;
    assert(snapshotMessages(snapshot) && !snapshot.count);
    assert(pkgMsgUpdate("HS5TQA-1", "hello", 7, 2) == 0);
    assert(storeReceived("HS5TQA-1", numbered("7"), "peer reply") == 1);
    slots[0].time = 100;
    slots[1].time = 50;
    assert(snapshotMessages(snapshot) && snapshot.count == 2);
    assert(snapshot.rows[0].rxtx && !slots[0].rxtx);
    assert(snapshot.rows[1].text != slots[0].text);
    char *owned = slots[0].text;
    failAfter = 0;
    assert(pkgMsgUpdate("HS5TQA-1", "longer text", 7, 1) == -1);
    assert(slots[0].text == owned && !strcmp(owned, "hello") && slots[0].time == 100 && slots[0].ack == 2);
    failAfter = 0;
    assert(pkgMsgUpdate("HS5TQA-1", "new", 7, 1) == 0 && slots[0].text == owned);
    assert(!snapshotMessages(snapshot));
    failAfter = 1;
    assert(!snapshotMessages(snapshot));
    assert(snapshot.count == 2 && !strcmp(snapshot.rows[1].text, "hello"));
    assert(pkgMsgUpdate("HS5TQA-1", "larger replacement", 7, 1) == 0);
    assert(!strcmp(snapshot.rows[1].text, "hello"));
    assert(acknowledge("HS5TQA", 7) == -1 && acknowledge("TQA-1", 7) == -1);
    assert(acknowledge("hs5tqa-1", 7) == 0 && slots[0].ack == -2 && slots[1].ack == -1);
    clearHistory();
}

static void checkQueueFailure()
{
    const unsigned before = sends;
    const uint8_t saved = config.msg_retry;
    for (const uint8_t retries : {0, 2})
    {
        config.msg_retry = retries;
        for (const bool full : {true, false})
        {
            queueFull = full;
            noChannels = !full;
            const unsigned dropped = status.dropCount;
            assert(!sendAPRSMessage("HS5TQA-1", "hello", false));
            assert(status.dropCount == dropped + 1 && sends == before);
            MessageHistorySnapshot copy;
            assert(snapshotMessages(copy) && copy.count == 1 && copy.rows[0].ack == 0);
            queueFull = noChannels = false;
            slots[0].time = 100;
            sendAPRSMessageRetry();
            assert(sends == before);
            clearHistory();
        }
    }
    failAfter = 0;
    assert(queueMessage("HS5TQA-1", "hello", false) == SendResult::Unavailable);
    assert(!slots[0].text && sends == before);
    config.msg_retry = 0;
    assert(sendAPRSMessage("HS5TQA-1", "hello", false));
    assert(sends == before + 1 && slots[0].ack == -2);
    assert(deliveryOf(slots[0]) == Delivery::Sent && slots[0].retryBudget == 0);
    clearHistory();
    config.msg_retry = saved;

    // While the producer is outside the lock there must be no visible success
    // or retry. Completion cannot overwrite a rejection or another message.
    assert(pkgMsgUpdate("HS5TQA-1", "first", 1, awaitingQueue) == 0);
    MessageHistorySnapshot copy;
    assert(snapshotMessages(copy) && !copy.count);
    assert(reject("HS5TQA-1", 1) == 0);
    finishEnqueue(0, 1, true, 2);
    assert(!slots[0].ack);
    clearHistory();
    assert(pkgMsgUpdate("HS5TQA-1", "second", 2, awaitingQueue) == 0);
    finishEnqueue(0, 1, false, 0);
    assert(slots[0].ack == awaitingQueue);
    assert(acknowledge("HS5TQA-1", 2) == 0);
    finishEnqueue(0, 2, false, 0);
    assert(slots[0].ack == -2);
    clearHistory();
}

static bool completeQueuedRetry(int index, time_t now, uint16_t interval, const Retry &ticket)
{
    if (!retryIsCurrent(index, now, interval, ticket))
        return false;
    finishRetry(index, now, ticket, RetryResult::Consumed);
    return true;
}

static void checkRetryQueueFull()
{
    assert(pkgMsgUpdate("HS5TQA-1", "hello", 1, 1) == 0);
    slots[0].time = 100;
    const unsigned before = sends;
    const unsigned dropped = status.dropCount;
    queueFull = true;
    sendAPRSMessageRetry();
    assert(sends == before && status.dropCount == dropped + 1);
    assert(slots[0].ack == 1 && slots[0].time > 100);
    queueFull = false;
    sendAPRSMessageRetry(); // Still inside the retry interval.
    assert(sends == before && slots[0].ack == 1);
    slots[0].time = 100;
    ackOnSend = true; // An ACK during the handoff wins over the retry result.
    sendAPRSMessageRetry();
    ackOnSend = false;
    assert(sends == before + 1 && slots[0].ack == sentAck);
    clearHistory();
}

static void checkRetries()
{
    ackOnSend = true;
    sendAPRSMessage("HS5TQA-1", "hello", false);
    assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :hello{1" && slots[0].ack == -2);
    ackOnSend = false;
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :reply{12");
    assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack12");
    assert(slots[1].rxtx && !strcmp(slots[1].text, "reply") && slots[1].ack == -1);
    assert(pkgMsgUpdate("HS5TQA-1", "hello", 1, 2) == 0);
    slots[0].time = 100;
    int index = 0;
    Retry ticket;
    assert(!readNextRetry(index, 129, 30, ticket) && index == PKGLISTSIZE);
    index = 0;
    assert(readNextRetry(index, 130, 30, ticket) && completeQueuedRetry(index, 130, 30, ticket));
    assert(slots[0].ack == 1 && slots[0].time == 130 && slots[0].retryBudget == 2);
    assert(!completeQueuedRetry(index, 130, 30, ticket));
    assert(!readNextRetry(index, 159, 30, ticket));
    index = 0;
    assert(readNextRetry(index, 160, 30, ticket));
    assert(completeQueuedRetry(index, 160, 30, ticket) && slots[0].time == 160 && !slots[0].ack);
    assert(!readNextRetry(index, 190, 30, ticket));

    // A late scan starts its next interval at the actual attempt.
    slots[0].ack = 2;
    index = 0;
    assert(readNextRetry(index, 195, 30, ticket) && completeQueuedRetry(index, 195, 30, ticket));
    assert(slots[0].time == 195 && !readNextRetry(index, 224, 30, ticket));
    index = 0;
    assert(readNextRetry(index, 225, 30, ticket));

    slots[0].ack = 2;
    const unsigned before = sends;
    ackOnFormat = true;
    sendAPRSMessageRetry();
    assert(slots[0].ack == -2 && sends == before);
    ackOnFormat = false;
    slots[0].ack = 1;
    sendAPRSMessageRetry();
    assert(!slots[0].ack && sends == before + 1 && sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :hello{1");
    clearHistory();
}

// The table holds nine characters of a call. A longer one is another station,
// even if it starts like the addressee.
static void checkAckSender()
{
    assert(sendAPRSMessage("HS5TQA-12", "hello", false) && slots[0].ack == config.msg_retry);
    handleIncomingAPRS("HS5TQA-123>APRS::W1AW     :ack1");
    assert(slots[0].ack == config.msg_retry);
    // A later colon cannot repair a missing separator after the addressee.
    const unsigned sentBefore = sends;
    for (const char *line : {"HS5TQA-12>APRS::W1AW     X:ack1", "HS5TQA-12>APRS::W1AW      :rej1",
                             "HS0GAT-10>APRS:}HS5TQA-12>APRS::W1AW     X:hello{78"})
    {
        handleIncomingAPRS(line);
        assert(slots[0].ack == config.msg_retry && !slots[1].text && sends == sentBefore);
    }
    // A text that begins with these letters is a message and gets an answer.
    const unsigned before = sends;
    handleIncomingAPRS("HS5TQA-12>APRS::W1AW     :acknowledged{12");
    assert(sends == before + 1 && sent == "W1AW>APE32L,WIDE1-1::HS5TQA-12:ack12");
    assert(slots[1].rxtx && slots[1].msgID == 12 && !strcmp(slots[1].text, "acknowledged"));
    handleIncomingAPRS("HS5TQA-12>APRS::W1AW     :ack1{13");
    assert(slots[0].ack == config.msg_retry && slots[2].rxtx && !strcmp(slots[2].text, "ack1"));
    // The numbers of a reply-ACK: ours, and one of the other station.
    handleIncomingAPRS("HS5TQA-12>APRS::W1AW     :ack1");
    assert(slots[0].ack == -2);
    assert(pkgMsgUpdate("HS5TQA-12", "hello", 45, 2) >= 0);
    handleIncomingAPRS("HS5TQA-12>APRS::W1AW     :ack45}AB");
    assert(std::any_of(slots, slots + PKGLISTSIZE, [](const msgType &row) { return row.msgID == 45 && row.ack == -2; }));
    clearHistory();
}

// APRS101 chapter 14: the text has no '{', '|' or '~', and a number has up to
// five letters or digits.
static void checkReservedSent()
{
    for (const char *text : {"a{b", "a|b", "a~b"})
    {
        const unsigned before = sends, dropped = status.dropCount;
        assert(!sendAPRSMessage("HS5TQA-1", text, false));
        assert(sends == before && status.dropCount == dropped + 1);
        assert(!slots[0].ack && !strcmp(slots[0].text, text)); // Listed as failed.
        clearHistory();
        // Encrypted, the text is not on the air.
        assert(sendAPRSMessage("HS5TQA-1", text, true));
        clearHistory();
    }
}

static void checkReservedReceived()
{
    const unsigned before = sends, drops = status.dropCount;
    const char *line = "HS5TQA-1>APRS::W1AW     :hello{77";
    failAfter = 0;
    handleIncomingAPRS(line);
    assert(!slots[0].text && sends == before && status.dropCount == drops + 1);
    handleIncomingAPRS(line);
    handleIncomingAPRS(line);
    assert(sends == before + 2 && sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack77");
    assert(!strcmp(slots[0].text, "hello") && !slots[1].text);
    clearHistory();
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :a{b{12");
    assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack12");
    assert(slots[0].rxtx && slots[0].msgID == 12 && !strcmp(slots[0].text, "a{b"));
    clearHistory();
    // A station with letters in its SSID: the ack goes to the whole name, and its own is taken.
    handleIncomingAPRS("WHO-IS>APJIW4,TCPIP*,qAC,AE5PL-JF::W1AW     :Thailand{AB");
    assert(sent == "W1AW>APE32L,WIDE1-1::WHO-IS   :ackAB" && !strcmp(slots[0].callsign, "WHO-IS"));
    assert(sendAPRSMessage("WHO-IS", "HS5TQA", false) && slots[1].ack == config.msg_retry);
    const std::string answer = "WHO-IS>APJIW4,TCPIP*,qAC,AE5PL-JF::W1AW     :ack" + std::to_string(slots[1].msgID);
    handleIncomingAPRS(answer.c_str());
    assert(slots[1].ack == -2);
    clearHistory();
}

static void checkRejected()
{
    assert(sendAPRSMessage("HS5TQA-1", "hello", false) && slots[0].ack == config.msg_retry);
    const unsigned before = sends;
    // Neither another number nor another station, nor a text of these letters.
    for (const char *line : {"HS5TQA-1>APRS::W1AW     :rej2", "HS5TQA-2>APRS::W1AW     :rej1",
                             "HS5TQA-1>APRS::W1AW     :rej", "HS5TQA-1>APRS::W1AW     :rejected 1"})
        handleIncomingAPRS(line);
    // The last two are messages without a number.
    assert(slots[0].ack == config.msg_retry && sends == before);
    assert(!strcmp(slots[1].text, "rej") && !strcmp(slots[2].text, "rejected 1") && !slots[3].text);
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :rej1");
    assert(!slots[0].ack && !slots[3].text && sends == before); // Failed, no answer to it.
    assert(deliveryOf(slots[0]) == Delivery::Failed);
    slots[0].time = 0;
    sendAPRSMessageRetry();
    assert(sends == before);
    // An ACK that came first stays.
    slots[0].ack = -2;
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :rej1");
    assert(slots[0].ack == -2);
    // A text with a number is a message, whatever its first letters.
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :rejoin{7");
    assert(sends == before + 1 && slots[3].rxtx && !strcmp(slots[3].text, "rejoin"));
    clearHistory();
}

// Page 71: a message without a number is not to be acknowledged. It is still
// a message.
static void checkUnnumbered()
{
    const unsigned before = sends;
    for (const char *line : {"HS5TQA-1>APRS::W1AW     :Testing", "HS5TQA-1>APRS::W1AW     :Another",
                             "HS5TQA-1>APRS::W1AW     :Testing", "HS5TQA-1>APRS::W1AW     :a {b c}",
                             "HS5TQA-1>APRS::W1AW     :long{123456", "HS5TQA-1>APRS::W1AW     :short{1}"})
        handleIncomingAPRS(line);
    assert(sends == before);
    const char *const texts[] = {"Testing", "Another", "a {b c}", "long{123456", "short{1}"};
    for (int i = 0; i < 5; ++i)
        assert(slots[i].rxtx && slots[i].ack == -1 && !strcmp(slots[i].text, texts[i]));
    assert(!slots[5].text);
    // The examples of the standard, with and without a number.
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :Testing{003");
    assert(sends == before + 1 && sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack003" && slots[5].msgID == 3);
    // Letters are a number too. Two of them are two messages.
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :one{AB");
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :two{CD");
    assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ackCD");
    assert(!strcmp(slots[6].text, "one") && !strcmp(slots[7].text, "two"));
    clearHistory();
}

// Page 71: the number is a text of one to five letters or digits. It names the
// message of its sender, so 1A, 1B, 1 and 001 are four of them.
static void checkNumberText()
{
    const char *const numbers[] = {"1A", "1B", "1", "001", "1a", "ABCDE", "12345"};
    const auto receive = [](const std::string &text, const std::string &number) {
        handleIncomingAPRS(("HS5TQA-1>APRS::W1AW     :" + text + "{" + number).c_str());
        assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack" + number);
    };
    int row = 0;
    for (const char *number : numbers)
    {
        receive(std::string("text ") + number, number);
        receive(std::string("text ") + number, number); // Repeated: one row, but an ACK again.
        assert(slots[row].text && slots[row].text == std::string("text ") + number);
        assert(!slots[++row].text);
    }
    // The sender starts again with its numbers. Both texts are messages.
    receive("later", "1A");
    assert(!strcmp(slots[0].text, "text 1A") && !strcmp(slots[row].text, "later") && !slots[row + 1].text);
    ++row;
    // A repeat may acknowledge more behind the brace than the first one.
    receive("reply", "45}");
    receive("reply", "45}AB");
    assert(!strcmp(slots[row].text, "reply") && !slots[row + 1].text);
    clearHistory();

    // Our own numbers are decimal. Only the same text names one.
    msgID = 11;
    assert(sendAPRSMessage("HS5TQA-1", "hello", false) && slots[0].msgID == 12);
    for (const char *answer : {"ack12A", "ack012", "ack1", "rej12A", "rej012", "ackA12", "ack65548", "ack99999"})
    {
        handleIncomingAPRS(("HS5TQA-1>APRS::W1AW     :" + std::string(answer)).c_str());
        assert(slots[0].ack == config.msg_retry && !slots[1].text);
    }
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :ack12}AB");
    assert(slots[0].ack == -2);
    clearHistory();
}

// Another message may take the row of a retry.
static void checkEviction()
{
    const std::string body(255, 'A');
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        assert(pkgMsgUpdate("HS5TQA-12", body.c_str(), i, 2) == i);
        slots[i].time = 100 + i;
    }
    int index = 0;
    Retry ticket;
    assert(readNextRetry(index, 500, 30, ticket) && index == 0);
    assert(pkgMsgUpdate("NEW", "evicted", 77, 1) == 0);
    assert(!completeQueuedRetry(index, 500, 30, ticket));
    assert(ticket.text == body);
    clearHistory();
}

// A page asks for the table again only after a new version.
static void checkVersion()
{
    uint32_t last = messageHistoryVersion();
    const auto changed = [&] { const uint32_t was = last; last = messageHistoryVersion(); return last != was; };
    MessageHistorySnapshot copy;
    Retry ticket;
    int index = 0;
    assert(snapshotMessages(copy) && !readNextRetry(index, 500, 30, ticket) && !changed());
    assert(pkgMsgUpdate("W1AW", "text", 1, 2) == 0 && changed());
    slots[0].time = 100;
    index = 0;
    assert(readNextRetry(index, 500, 30, ticket) && !changed());
    assert(completeQueuedRetry(index, 500, 30, ticket) && changed());
    assert(reject("W1AW", 2) < 0 && acknowledge("W1AW", 2) < 0 && !changed());
    assert(reject("W1AW", 1) == 0 && changed());
    assert(acknowledge("W1AW", 1) == 0 && changed());
    assert(storeReceived("W1AW", numbered("1"), "text") == 1 && changed());
    clearHistory();
}

static void checkConcurrent()
{
    std::atomic<unsigned> seen[2001]{};
    auto writer = [&] {
        for (int i = 0; i < 1000; ++i)
        {
            const auto id = nextId();
            assert(id > 0 && id <= 2000 && seen[id]++ == 0);
            const auto text = std::to_string(id);
            assert(pkgMsgUpdate("W1AW", text.c_str(), id, 2) >= 0);
            acknowledge("W1AW", id);
        }
    };
    std::thread a(writer), b(writer);
    for (unsigned pass = 0; pass < 500; ++pass)
    {
        MessageHistorySnapshot copy;
        if (snapshotMessages(copy))
            for (size_t i = 0; i < copy.count; ++i)
                assert(std::to_string(copy.rows[i].msgID) == copy.rows[i].text);
    }
    a.join();
    b.join();
    assert(msgID == 2000);
    clearHistory();
}

// The ACK goes to the station that wrote the message, not to the IGate that
// sent it on, and an ACK that comes through an IGate counts.
static void checkThirdParty()
{
    const std::string gate = "HS0GAT-10>APRS,WIDE1-1:}", hello = "HS5TQA-1>APRS,TCPIP,HS0GAT-10*::W1AW     :hello{78";
    clearHistory();
    handleIncomingAPRS((gate + hello).c_str());
    assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack78" && !strcmp(slots[0].callsign, "HS5TQA-1"));
    sendAPRSMessage("HS5TQA-1", "hi", false);
    assert(slots[1].ack > 0);
    handleIncomingAPRS((gate + "HS5TQA-1>APRS,TCPIP,HS0GAT-10*::W1AW     :ack1").c_str());
    assert(slots[1].ack == -2);
    // This is only text.
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :smile :}{79");
    assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack79" && !strcmp(slots[2].text, "smile :}"));
    clearHistory();

    // No answer and no entry: a packet nested in another one, a damaged inner
    // header, and what this station sent itself and hears again.
    const unsigned before = sends;
    std::string nested = hello;
    for (int depth = 0; depth < 20; ++depth)
        handleIncomingAPRS((gate + (nested = gate + nested)).c_str());
    for (const char *inner : {"", ":", "}", "::", "::W1AW     :hello{78", ">APRS::W1AW     :hello{78", "->APRS::W1AW     :hello{78",
                              "HS5TQA-1::W1AW     :hello{78", "HS5TQA-1", "HS5TQA-1>APRS", "HS5TQA-1>APRS:", "HS5TQA-1>APRS:W1AW     :hello{78",
                              "HS5T A-1>APRS::W1AW     :hello{78", "HS5TQA\x81""1>APRS::W1AW     :hello{78", "HS5TQA-1*>APRS::W1AW     :hello{78",
                              "HS5TQA-100>APRS::W1AW     :hello{78", "HS5TQA-1>APRS:>status ::W1AW     :hello{78", "HS5TQA-1>APRS::W1AW",
                              "HS5TQA-1>APRS::W1AW     hello{78", "W1AW>APE32L,TCPIP,HS0GAT-10*::W1AW     :hello{78",
                              "W1AW>APE32L,TCPIP,HS0GAT-10*::HS5TQA-1 :hello{78", "W1AW>APE32L,TCPIP,HS0GAT-10*::HS5TQA-1 :ack78"})
        handleIncomingAPRS((gate + inner).c_str());
    const size_t text = hello.find("hello");
    for (size_t size = 0; size <= text; ++size) // Up to the text.
        handleIncomingAPRS((gate + hello.substr(0, size)).c_str());
    assert(sends == before && std::none_of(slots, slots + PKGLISTSIZE, [](const msgType &slot) { return slot.text; }));
    // Cut before the number it is a message that asks for no answer.
    handleIncomingAPRS((gate + hello.substr(0, text + 5)).c_str());
    assert(sends == before && !strcmp(slots[0].text, "hello") && !strcmp(slots[0].callsign, "HS5TQA-1"));
    clearHistory();
}

static void checkCommandsAreText()
{
    static const char *const commands[] = {"AT", "AT+RESET", "AT+AT_CMD_MSG=1", "AT+HTTP_PASSWORD=\"x\"", "AT+WIFI0PASS?"};
    for (const bool encrypted : {false, true})
    {
        config.msg_encrypt = encrypted;
        unsigned number = 40;
        for (const char *command : commands)
        {
            const unsigned before = sends;
            const std::string id = std::to_string(number++);
            handleIncomingAPRS(("HS5TQA-1>APRS::W1AW     :" + std::string(encrypted ? "<" : "") + command + "{" + id).c_str());
            // Stored and acknowledged like any other text, with no other reply.
            assert(!commandsRun && sends == before + 1);
            assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack" + id);
            const auto *row = std::find_if(slots, slots + PKGLISTSIZE, [&](const msgType &slot) {
                return slot.text && slot.msgID == number - 1;
            });
            assert(row != slots + PKGLISTSIZE && row->rxtx && !strcmp(row->text, command));
        }
        clearHistory();
    }
    // Encrypted chat still goes both ways.
    sendAPRSMessage("HS5TQA-1", "hello", true);
    assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :<hello{1");
    const unsigned before = sends;
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :not encrypted{9");
    assert(sends == before);
    config.msg_encrypt = false;
    clearHistory();
}

// A message that no line can hold is refused as a whole. The chat page shows it
// as failed (TF), and no retry is spent on it.
static void checkTooLong()
{
    const std::string text(messageTextMax, 'x');
    const char *const longPath = "WIDE1-1,WIDE2-2,TRACE3-3,HS5TQA-10";
    const unsigned dropped = status.dropCount, before = sends;
    path = longPath;
    assert(!sendAPRSMessage("HS5TQA-1", text.c_str(), false));
    path = "WIDE1-1";
    assert(status.dropCount == dropped + 1 && sends == before);
    assert(slots[0].text == text && !slots[0].ack && !slots[0].rxtx);
    int index = 0;
    Retry ticket;
    assert(!readNextRetry(index, time(nullptr) + 100000, 30, ticket));
    assert(sendAPRSMessage("HS5TQA-1", text.c_str(), false) && status.dropCount == dropped + 1);
    assert(slots[1].text == text && slots[1].ack == config.msg_retry && sends == before + 1);

    // The path became longer since: the next retry ends the message.
    slots[1].time = 100;
    slots[1].ack = 3;
    path = longPath;
    sendAPRSMessageRetry();
    assert(!slots[1].ack && status.dropCount == dropped + 2 && sends == before + 1);

    // The retry ticket has no room for more, even where the line has.
    path = "";
    assert(!sendAPRSMessage("HS5TQA-1", (text + "x").c_str(), false) && !slots[2].ack);
    path = "WIDE1-1";
    clearHistory();
}

static void checkSignedParts()
{
    using fw::signed_at::Receiver;
    msgQueue = slots;
    clearHistory();
    const auto rows = [] { return std::count_if(slots, slots + PKGLISTSIZE, [](const msgType &row) { return row.text; }); };
    for (const auto taken : {Receiver::Taken::Yes, Receiver::Taken::Dropped})
    {
        // A part is no chat, and only a part that was kept gets an ACK.
        fw::signed_at::nextTaken = taken;
        const unsigned before = sends;
        handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :#001Bxyz{77");
        assert(fw::signed_at::offered == "HS5TQA-1 #001Bxyz" && !rows());
        assert(sends == before + (taken == Receiver::Taken::Yes));
        assert(taken != Receiver::Taken::Yes || sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack77");
        handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :#001Bxyz");
        handleIncomingAPRS("HS5TQA-1>APRS::W2AW     :#001Bother");
        assert(sends == before + (taken == Receiver::Taken::Yes) && fw::signed_at::offered == "HS5TQA-1 #001Bxyz");
    }
    fw::signed_at::nextTaken = Receiver::Taken::Chat;
    // Through an IGate: the signature is for the station that wrote it.
    fw::signed_at::nextTaken = Receiver::Taken::Yes;
    handleIncomingAPRS("HS0GAT-10>APRS,WIDE1-1:}HS5TQA-1>APRS,TCPIP,HS0GAT-10*::W1AW     :#001Cxyz{80");
    assert(fw::signed_at::offered == "HS5TQA-1 #001Cxyz" && sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :ack80" && !rows());
    // The number goes along, without the ACK that a reply can carry.
    assert(fw::signed_at::offeredNumber == "80");
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :AT+DIM?{MM}AA");
    assert(fw::signed_at::offered == "HS5TQA-1 AT+DIM?" && fw::signed_at::offeredNumber == "MM" && !rows());
    handleIncomingAPRS("HS5TQA-1>APRS::W1AW     :AT+DIM?");
    assert(fw::signed_at::offeredNumber.empty() && !rows());
    fw::signed_at::nextTaken = Receiver::Taken::Chat;
    sendAPRSMessageOnce("HS5TQA-1", "#001?AB");
    assert(sent == "W1AW>APE32L,WIDE1-1::HS5TQA-1 :#001?AB" && !rows());
    clearHistory();
    msgQueue = nullptr;
}

// A repeat has the form of the first one, whatever the setting is by then.
static void checkRepeatForm()
{
    clearHistory();
    for (const bool setting : {true, false})
        for (const bool encrypt : {true, false})
        {
            config.msg_encrypt = setting;
            assert(sendAPRSMessage("HS5TQA-1", "#001 1/1 OK", encrypt));
            const std::string first = sent;
            assert((first.find(":<#001 1/1 OK{") != std::string::npos) == encrypt);
            const unsigned before = sends;
            for (auto &slot : slots)
                slot.time = slot.text ? 100 : 0;
            sendAPRSMessageRetry();
            assert(sends == before + 1 && sent == first);
            clearHistory();
        }
    config.msg_encrypt = false;
}

int main()
{
    checkSignedParts();
    checkSnapshots();
    checkQueueFailure();
    checkRetries();
    checkRetryQueueFull();
    checkRepeatForm();
    checkAckSender();
    checkReservedSent();
    checkReservedReceived();
    checkRejected();
    checkUnnumbered();
    checkNumberText();
    checkThirdParty();
    checkCommandsAreText();
    checkEviction();
    checkVersion();
    checkTooLong();
    checkConcurrent();
    puts("Message history, ACK, retry, page ownership and concurrency passed");
}
