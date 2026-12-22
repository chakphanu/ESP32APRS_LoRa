#include "batch_sender.h"
#include "signed_batch.h"
#include "signed_commands.h"
#include "signed_confirmation.h"
#include "signed_session.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace fw;
using namespace fw::signed_at;
using Kind = Event::Kind;
using Taken = Receiver::Taken;
extern unsigned long hashes;

struct Signed
{
    std::string sender, device, commands;
    std::vector<std::string> parts; // As the script prints them: commands first.
};
#include "cases.inc"
#include "rules.inc"

struct Flash final : IndexStore
{
    uint32_t next = 0;
    unsigned saves = 0;
    bool works = true;
    bool save(uint32_t value) override
    {
        ++saves;
        if (works)
            next = value;
        return works;
    }
};

// A device that keeps its flash over a restart.
struct Device
{
    explicit Device(const char *line, const char *device = "0000A1B2C3D4") : id(device)
    {
        assert(readKey(line, key));
        flash.next = key.next;
        restart();
    }
    void restart()
    {
        key.next = flash.next;
        receiver = std::make_unique<Receiver>(key, id.c_str(), flash);
    }
    Taken take(const std::string &sender, const std::string &text) { return receiver->receive(call.c_str(), sender.c_str(), text.c_str(), now); }
    bool offer(const std::string &sender, const std::string &text) { return take(sender, text) != Taken::Chat; }
    Event send(const std::string &sender, const std::vector<std::string> &parts)
    {
        Event result;
        for (const auto &part : parts)
        {
            offer(sender, part);
            const Event event = receiver->poll(now += 10000, clock);
            if (event.kind != Kind::None)
            {
                assert(result.kind == Kind::None);
                result = event;
            }
        }
        return result;
    }
    Event send(const Signed &batch) { return send(batch.sender, batch.parts); }
    // Wait until something happens, at most for the given time.
    Event wait(uint32_t time)
    {
        for (const uint32_t start = now; now - start < time; now += 1000)
        {
            const Event event = receiver->poll(now, clock);
            if (event.kind != Kind::None)
                return event;
        }
        return {};
    }

    Key key;
    Flash flash;
    std::string id, call = "N0CALL-10";
    std::unique_ptr<Receiver> receiver;
    uint32_t clock = signedAt;
    uint32_t now = UINT32_MAX - 60000; // The clock wraps around during the tests.
};

// Make the checksum fit, as somebody would who changes a part. Commands are in
// one part here, and the signature is from another batch if there is none.
static std::vector<std::string> withChecksum(std::vector<std::string> parts, const Signed &rest = {})
{
    std::string text = parts[0].substr(5, expiryChars) + parts[0].substr(5 + headChars);
    for (size_t i = 1; i < std::max(parts.size(), rest.parts.size()); ++i)
        text += (i < parts.size() ? parts : rest.parts)[i].substr(5);
    uint8_t hash[32];
    lms::sha256({{text.data(), text.size()}, {nullptr, 0}, {nullptr, 0}}, hash);
    const uint32_t check = (uint32_t{hash[0]} << 24 | hash[1] << 16 | hash[2] << 8 | hash[3]) >> 2;
    for (size_t i = 0; i < checkChars; ++i)
        parts[0][5 + headChars - 1 - i] = "0123456789ABCDEFGHIJKLMNOPQRSTUV"[check >> 5 * i & 31];
    return parts;
}

static void testVectors()
{
    static_assert(sizeof(rfcKey) == lms::publicKeySize && sizeof(rfcSignature) == lms::signatureSize(5));
    assert(lms::height(rfcKey) == 5);
    const auto valid = [](auto change) {
        uint8_t key[sizeof(rfcKey)], signature[sizeof(rfcSignature)], message[sizeof(rfcMessage)];
        memcpy(key, rfcKey, sizeof(key));
        memcpy(signature, rfcSignature, sizeof(signature));
        memcpy(message, rfcMessage, sizeof(message));
        uint32_t index = 5;
        change(key, signature, message, index);
        return lms::verify(key, index, signature, message, sizeof(message));
    };
    hashes = 0;
    assert(valid([](auto &&...) {}));
    printf("RFC 9858 signature: %lu hashes\n", hashes);
    for (size_t i = 0; i < sizeof(rfcKey); ++i)
        assert(!valid([i](auto &key, auto &&...) { key[i] ^= 1 << i % 8; }));
    for (size_t i = 0; i < sizeof(rfcSignature); ++i)
        assert(!valid([i](auto &, auto &signature, auto &&...) { signature[i] ^= 1 << i % 8; }));
    for (size_t i = 0; i < 8 * sizeof(rfcMessage); ++i)
        assert(!valid([i](auto &, auto &, auto &message, auto &) { message[i / 8] ^= 1 << i % 8; }));
    for (uint32_t i = 0; i < 70; ++i)
        assert(valid([i](auto &, auto &, auto &, uint32_t &index) { index = i; }) == (i == 5));
}

static void testKeys()
{
    Key key;
    for (size_t i = 0; i < strlen(smallKey); ++i)
    {
        std::string line = smallKey;
        line[i] ^= 1;
        assert(!readKey(line.c_str(), key));
        assert(!readKey(line.substr(0, i).c_str(), key));
    }
    assert(!readKey((std::string(smallKey) + "0").c_str(), key));
    assert(readKey((std::string(smallKey) + "\r\n").c_str(), key) && key.next == 0);
    // Uploading a key again never brings used signatures back, also not after another key.
    Key later, big, now;
    assert(readKey(smallKeyLater, later) && later.next == 5 && readKey(bigKey, big));
    KeyBook book;
    assert(book.valid() && !book.current(now));
    assert(book.install(key) && book.current(now) && now.next == 0);
    assert(book.install(later) && book.install(key) && book.current(now) && now.next == 5);
    book.advance(9);
    book.advance(7);
    assert(book.install(big) && book.current(now) && now.next == 0 && !memcmp(now.lms, big.lms, sizeof(big.lms)));
    book.advance(1);
    assert(book.install(key) && book.current(now) && now.next == 9 && !memcmp(now.lms, key.lms, sizeof(key.lms)));
    // A full book refuses a new key and keeps the present one. Known keys still work.
    for (uint8_t i = 2; i < KeyBook::capacity; ++i)
    {
        Key more = big;
        more.lms[lms::keyIdAt] ^= i;
        assert(book.install(more));
    }
    Key extra = big;
    extra.lms[lms::keyIdAt] ^= 99;
    assert(book.install(big) && !book.install(extra) && book.valid() && book.current(now) && now.next == 1);
    assert(book.install(later) && book.current(now) && now.next == 9);
    KeyBook damaged = book;
    damaged.count = KeyBook::capacity + 1;
    assert(!damaged.valid());
    damaged = book;
    damaged.version = 0xff;
    assert(!damaged.valid());
    damaged = book;
    damaged.lms[lms::keyIdAt] ^= 1; // The key in use must be in the book.
    assert(!damaged.valid());

    char call[callSize];
    assert(readCall(" n0call-0 ", call) && !strcmp(call, "N0CALL"));
    assert(readCall("n0call-10", call) && !strcmp(call, "N0CALL-10"));
    for (const char *bad : {"", " ", "N0 CALL", "N0CALL-100", "N0\nCALL", "-0"})
        assert(!readCall(bad, call));
}

static void testGoodBatches()
{
    for (const auto &[line, batch] : {std::pair{smallKey, &one}, {smallKey, &three}, {smallKey, &other}, {smallKey, &full}, {bigKey, &last}})
    {
        for (const auto &part : batch->parts)
            assert(part.size() <= 67);
        assert(batch->parts.size() == (batch->commands.size() + headChars + 61) / 62 + (line == bigKey ? 18 : 16));
        // In order, backwards, with every part twice, and in lower case callsigns.
        std::vector<std::string> back(batch->parts.rbegin(), batch->parts.rend()), twice = batch->parts;
        twice.insert(twice.end(), batch->parts.begin(), batch->parts.end());
        for (const auto &parts : {batch->parts, back, twice})
        {
            Device device(line);
            device.call = "n0call-10 ";
            const Event event = device.send(batch->sender, parts);
            assert(event.kind == Kind::Run && batch->commands == event.text && batch->sender == event.sender);
            assert(device.flash.saves == 1 && device.flash.next == event.index + 1 && device.receiver->next() == event.index + 1);
            assert(device.wait(2 * lifeLimit).kind == Kind::None);
        }
    }
    // The end of a message can lose its spaces.
    assert(three.parts[0].back() == ' ');
    auto trimmed = three.parts;
    trimmed[0].pop_back();
    Device device(smallKey);
    const Event event = device.send(three.sender, trimmed);
    assert(event.kind == Kind::Run && three.commands == event.text);
}

static void testChangedFields()
{
    // One changed character in every place of every message.
    unsigned refused = 0;
    for (size_t part = 0; part < one.parts.size(); ++part)
        for (size_t i = 0; i < one.parts[part].size(); ++i)
        {
            Device device(smallKey);
            auto parts = one.parts;
            parts[part][i] ^= 1;
            assert(device.send(one.sender, parts).kind != Kind::Run && !device.flash.saves);
            // Again with a checksum that fits, so that the signature decides.
            device.restart();
            parts = withChecksum(parts);
            if (parts != one.parts) // The change was in the checksum.
                refused += device.send(one.sender, parts).kind == Kind::WrongSignature;
            assert(!device.flash.saves);
        }
    assert(refused > 900);

    // Another device with the same key, another sender, another index.
    Device wrong(smallKey, "0000A1B2C3D5");
    assert(wrong.send(one).kind == Kind::WrongSignature && !wrong.flash.saves);
    assert(wrong.send(elsewhere).kind == Kind::Run);
    // The identity counts, not the callsign: taking the callsign of the other device opens nothing.
    Device renamed(smallKey);
    renamed.call = "N0CALL-11";
    assert(renamed.send(elsewhere).kind == Kind::WrongSignature);
    renamed.now += verifyGap;
    assert(renamed.send(one).kind == Kind::Run);
    Device right(smallKey);
    assert(right.send(elsewhere).kind == Kind::WrongSignature);
    assert(right.send("N0CALL-8", one.parts).kind == Kind::WrongSignature);
    assert(right.send("K1ABC", one.parts).kind == Kind::WrongSignature);
    auto moved = one.parts;
    for (auto &text : moved)
        text[3] = '9';
    assert(right.send(one.sender, moved).kind == Kind::WrongSignature && !right.flash.saves);
    right.now += verifyGap;
    assert(right.send(one).kind == Kind::Run);
    Device otherKey(bigKey);
    assert(otherKey.send(one).kind != Kind::Run);
}

static void testReplay()
{
    Device device(smallKey);
    assert(device.send(three).kind == Kind::Run && device.flash.next == 2);
    for (int i = 0; i < 2; ++i)
    {
        // The same index and a lower one, also after a restart.
        assert(device.send(three).kind == Kind::None && device.send(one).kind == Kind::None);
        assert(!device.offer(one.sender, one.parts[0]));
        device.restart();
    }
    assert(device.flash.saves == 1 && device.send(other).kind == Kind::Run);

    // The power fails after the index is stored and before the commands run.
    Device cut(smallKey);
    assert(cut.send(one).kind == Kind::Run && cut.flash.next == 1);
    cut.restart();
    assert(cut.send(one).kind == Kind::None && cut.send(three).kind == Kind::Run);

    // Without a stored index nothing runs. The same batch works later.
    Device worn(smallKey);
    worn.flash.works = false;
    assert(worn.send(one).kind == Kind::NotStored);
    worn.flash.works = true;
    assert(worn.send(one).kind == Kind::Run);

    // The last index of a key, and none after it.
    Device end(bigKey);
    assert(end.send(last).kind == Kind::Run && end.flash.next == 1024);
    end.restart();
    assert(end.send(last).kind == Kind::None && !end.offer("N0CALL", "#100Axxx"));
}

static void testExpiry()
{
    // Signed for 24 hours, rounded up to a full hour.
    const uint32_t end = (signedAt / 3600 + 25) * 3600;
    const auto send = [](uint32_t clock, const char *key = smallKey, const Signed &batch = one) {
        Device device(key);
        const uint32_t before = device.flash.next;
        device.clock = clock;
        const Kind kind = device.send(batch).kind;
        assert(device.flash.next > before);
        // It is used up, also if the device forgets the time or learns it.
        for (const uint32_t later : {0u, signedAt})
        {
            device.clock = later;
            assert(device.send(batch).kind == Kind::None);
        }
        return kind;
    };
    assert(send(end - 1) == Kind::Run);
    assert(send(end) == Kind::Expired && send(UINT32_MAX) == Kind::Expired);
    // Without the time nobody knows. Some devices never have it: for them there
    // are batches without an expiry.
    assert(send(0) == Kind::NoClock);
    for (const uint32_t clock : {0u, signedAt, end, UINT32_MAX})
        assert(send(clock, lossKey, endless) == Kind::Run);
}

static void testLoss()
{
    // Lose every single part in turn, then every pair with the command parts.
    static const std::string letters = "abczABCDEFGHIJKLMNOP";
    assert(three.parts.size() == letters.size());
    for (size_t i = 0; i < letters.size(); ++i)
    {
        Device device(smallKey);
        auto parts = three.parts;
        parts.erase(parts.begin() + i);
        assert(device.send(three.sender, parts).kind == Kind::None);
        const Event ask = device.wait(askAfter + 1000);
        assert(ask.kind == Kind::Ask && ask.text == std::string(1, letters[i]) && three.sender == ask.sender);
        const Event event = device.send(three.sender, {three.parts[i]});
        assert(event.kind == Kind::Run && three.commands == event.text);
    }
    // Without any command part only the last is known to be missing. Then it tells the rest.
    Device device(smallKey);
    std::vector<std::string> signature(three.parts.begin() + 4, three.parts.end());
    assert(device.send(three.sender, signature).kind == Kind::None);
    Event ask = device.wait(lifeLimit);
    assert(ask.kind == Kind::Ask && !strcmp(ask.text, "z"));
    assert(device.send(three.sender, {three.parts[3]}).kind == Kind::None);
    ask = device.wait(lifeLimit);
    assert(ask.kind == Kind::Ask && !strcmp(ask.text, "abc"));
    // Without an answer it repeats that a few times, and then forgets the batch.
    unsigned asks = 1;
    while (device.wait(lifeLimit).kind == Kind::Ask)
        ++asks;
    assert(asks == 4 && device.send(three.sender, {three.parts[0], three.parts[1], three.parts[2]}).kind == Kind::None);

    // With less than half of the parts it stays silent, and forgets the batch.
    Device quiet(smallKey);
    assert(quiet.send(one.sender, {one.parts.begin(), one.parts.begin() + 8}).kind == Kind::None);
    assert(quiet.wait(lifeLimit).kind == Kind::None);
    assert(quiet.send(one.sender, {one.parts.begin() + 8, one.parts.end()}).kind == Kind::None);
}

static void testOversizeAndChat()
{
    Device device(bigKey);
    for (const char *chat : {"", "#", "#0", "#00", "#000", "#000A", "#000a", "#0000", "#000S!!", "#000d!!", "#0004AT", "#000Ahello", "#0000AT", "#0000F893000000", "#0000F89300000AT", "#0000F8W3000000AT", "#0000F89300000WAT",
                             "#0000hello", "#00W0F893000000AT", "#00a0F893000000AT", "hello", "AT+RESET", "#000aF893000000AT{1", "#000aF893000000AT~", "#V000F893000000AT", "#HELLO world"})
        assert(!device.offer("N0CALL", chat));
    const std::string head = "#000";
    assert(!device.offer("N0CALL", head + "0F893000000AT" + std::string(51, 'x')));
    assert(!device.offer("N0CALL", head + "0F893000000AT" + std::string(100000, 'x')));
    assert(!device.offer("N0CALL", head + "A" + std::string(61, '!')) && !device.offer("N0CALL", head + "A" + std::string(63, '!')));
    assert(!device.offer("N0CALL", head + "R" + std::string(62, '!')) && device.offer("N0CALL", head + "R" + std::string(56, '!')));
    assert(!device.offer("N0CALLN0CALL", head + "0F893000000AT") && !device.offer("", head + "0F893000000AT"));
    assert(device.offer("N0CALL", head + "0F893000000AT" + std::string(50, 'x')));
    // A height 5 key has 16 signature parts.
    Device small(smallKey);
    assert(!small.offer("N0CALL", head + "Q" + std::string(62, '!')) && !small.offer("N0CALL", head + "R" + std::string(56, '!')));
    // Characters that stand for more than 32 bits.
    auto parts = one.parts;
    parts[1].replace(5, 62, 62, 'u');
    assert(small.send(one.sender, withChecksum(parts)).kind == Kind::WrongSignature);
    // Nothing is accepted without an identity and a callsign of its own.
    for (const char *shortId : {"", "0000A1B2C3D"})
        assert(!Device(smallKey, shortId).offer(one.sender, one.parts[0]));
    Device nameless(smallKey);
    nameless.call = "";
    assert(!nameless.offer(one.sender, one.parts[0]));
    char id[deviceIdSize];
    writeDeviceId(0x0a01b2c3d4e5, id);
    assert(!strcmp(id, "0A01B2C3D4E5"));
}

static std::string changed(std::string part, size_t at = 20)
{
    part[at] = part[at] == 'B' ? 'C' : 'B'; // Always a character that a part can have.
    return part;
}

static void testFlood()
{
    // Strangers send parts of batches without end, many between two real ones.
    // They cannot take the places that are for the callsign of the device.
    Device device(smallKey);
    unsigned answers = 0;
    hashes = 0;
    Event result;
    unsigned stranger = 0;
    const uint32_t start = device.now;
    for (const auto &part : one.parts)
    {
        assert(device.take(one.sender, part) == Taken::Yes);
        for (int i = 0; i < 1000; ++i, ++stranger)
        {
            auto fake = changed("#00" + std::string(1, "0123456789ABCDEFGHIJKLMNOPQRSTUV"[stranger % 32]) + one.parts[1 + stranger % 16].substr(4));
            device.offer("X" + std::to_string(stranger % 7) + "YZ", fake);
            const Event event = device.receiver->poll(device.now += 10, device.clock);
            answers += event.kind == Kind::Ask || event.kind == Kind::WrongSignature;
            if (event.kind == Kind::Run)
                result = event;
        }
    }
    assert(result.kind == Kind::Run && one.commands == result.text);
    printf("Flood: %u foreign messages, %lu hashes, %u answers\n", stranger, hashes, answers);
    assert(answers <= answerLimit);

    // Work is limited by time, not by the number of messages: one signature or
    // 64 combinations in each gap. The worst sender knows the checksum rule.
    const auto work = [](uint32_t time) { return places * (time / matchGap + 2) * 64 + places * (time / verifyGap + 2) * 26ul * 255; };
    assert(hashes < work(device.now - start));
    Device busy(smallKey);
    hashes = 0;
    const uint32_t begin = busy.now;
    for (int i = 0; i < 1000; ++i)
        for (const auto &part : one.parts)
        {
            busy.offer("X1YZ", i % 2 ? changed(part) : part);
            busy.receiver->poll(busy.now += 1, busy.clock);
        }
    printf("17000 messages in 17 s: %lu hashes\n", hashes);
    assert(hashes && hashes < work(busy.now - begin) && !busy.flash.saves);

    // Answers to senders nobody has checked are limited, and cost more than they send.
    Device loud(bigKey);
    unsigned parts = 0;
    answers = 0;
    const uint32_t from = loud.now;
    for (uint32_t batch = 0; batch < 100; ++batch)
    {
        char index[4];
        writeIndex(batch, index);
        for (char kind = 'A'; kind < 'A' + 9; ++kind)
            parts += loud.take("X1YZ", "#" + std::string(index) + kind + std::string(62, '!')) == Taken::Yes;
        for (int i = 0; batch % 2 && i < 600; ++i) // Two batches at a time.
            answers += loud.receiver->poll(loud.now += 1000, loud.clock).kind != Kind::None;
    }
    const unsigned hours = (loud.now - from) / 3600000 + 1;
    assert(parts == 900 && answers <= hours * answerLimit && answers >= (hours - 2) * answerLimit);
}

static void testPlaces()
{
    // One forged part with a higher index, also from the same callsign, does not stop a batch.
    for (const char *forger : {"N0CALL-7", "N0CALL-15", "X1YZ"})
        for (const Signed *batch : {&one, &other})
        {
            Device device(smallKey);
            Event event;
            assert(device.take(forger, "#00VA" + std::string(62, '!')) == Taken::Yes);
            for (const auto &part : batch->parts)
            {
                assert(device.take(batch->sender, part) == Taken::Yes);
                device.offer(forger, "#00VB" + std::string(62, '!'));
                event = device.receiver->poll(device.now += 10000, device.clock);
            }
            assert(event.kind == Kind::Run && batch->commands == event.text);
        }

    // Batches that make progress keep their places. What finds none is not reported as taken.
    const auto part = [](char index, char kind) { return "#00" + std::string(1, index) + kind + std::string(62, '!'); };
    Device full(smallKey);
    assert(full.take("X1YZ", part('5', 'A')) == Taken::Yes && full.take("X1YZ", part('6', 'A')) == Taken::Yes);
    assert(full.take("X1YZ", part('7', 'A')) == Taken::Dropped && full.take("K1ABC", other.parts[0]) == Taken::Dropped);
    // The callsign of the device has two places more.
    assert(full.take("N0CALL", part('5', 'A')) == Taken::Yes && full.take("N0CALL-7", part('5', 'A')) == Taken::Yes);
    assert(full.take("N0CALL-7", one.parts[0]) == Taken::Dropped);
    full.now += staleAfter - 1;
    full.offer("X1YZ", part('6', 'B'));
    assert(full.take("X1YZ", part('5', 'A')) == Taken::Yes); // A repeated part is no progress.
    assert(full.take("K1ABC", other.parts[0]) == Taken::Dropped);
    full.now += 1;
    assert(full.send(other).kind == Kind::Run);
    // Of the batches without progress, the one with the fewest parts goes.
    Device old(smallKey);
    for (char kind = 'A'; kind < 'A' + 8; ++kind)
        old.send("X1YZ", {part('5', kind)});
    old.send("X1YZ", {part('6', 'A')});
    old.now += staleAfter;
    assert(old.take("X1YZ", part('7', 'A')) == Taken::Yes);
    const Event ask = old.wait(lifeLimit);
    assert(ask.kind == Kind::Ask && ask.index == 5 && !strcmp(ask.text, "zIJKLMNOP"));
}

static void testForgedParts()
{
    // Somebody uses the callsign of the sender and is first with a wrong version of a
    // part, or of six. The right one comes later and the batch runs without a request.
    for (const Signed *batch : {&one, &three, &full})
        for (size_t bad = 0; bad < batch->parts.size(); ++bad)
            for (const size_t count : {1, 6})
            {
                Device device(smallKey);
                for (size_t i = 0; i < count; ++i)
                    device.offer(batch->sender, changed(batch->parts[(bad + i) % batch->parts.size()]));
                const Event event = device.send(*batch);
                assert(event.kind == Kind::Run && batch->commands == event.text);
            }
    {
        // The wrong version is there and the right one got lost: it wants all parts again.
        Device device(smallKey);
        auto parts = one.parts;
        parts[5] = changed(parts[5]);
        assert(device.send(one.sender, parts).kind == Kind::None);
        assert(!strcmp(device.wait(lifeLimit).text, "*") && !device.flash.saves);
        assert(device.send(one).kind == Kind::Run);
    }
    // Any number of wrong versions before the right one.
    for (size_t bad = 0; bad < one.parts.size(); ++bad)
    {
        Device device(smallKey);
        for (int i = 0; i < 100; ++i)
        {
            std::string fake = one.parts[bad];
            fake[fake.size() - 1] = static_cast<char>('0' + i % 10);
            fake[fake.size() - 2] = static_cast<char>('A' + i / 10);
            device.offer(one.sender, fake);
        }
        assert(device.send(one).kind == Kind::Run);
        // More wrong ones right after it do not push it out at once.
        device.restart();
        device.flash.next = device.key.next = 0;
        device.restart();
        std::vector<std::string> rest = one.parts;
        rest.erase(rest.begin() + bad);
        std::string fake = one.parts[bad];
        device.offer(one.sender, one.parts[bad]);
        for (int i = 0; i < 11; ++i)
        {
            if (i == 5) // Repeated, so it is the newest one again.
                device.offer(one.sender, one.parts[bad]);
            fake[fake.size() - 1] = static_cast<char>('a' + i);
            device.offer(one.sender, fake);
        }
        assert(device.send(one.sender, rest).kind == Kind::Run);
    }

    // Commands with a checksum that fits, made by somebody who heard the signature.
    const auto forge = [](const std::string &commands) {
        return withChecksum({one.parts[0].substr(0, 5 + headChars) + commands}, one)[0];
    };
    assert(forge(one.commands) == one.parts[0]);
    Device device(smallKey);
    device.offer(one.sender, forge("AT+DIGI_EN=0"));
    device.offer(one.sender, forge("AT+RESET"));
    std::vector<std::string> rest(one.parts.begin() + 1, one.parts.end());
    assert(device.send(one.sender, rest).kind == Kind::WrongSignature);
    Event event = device.wait(verifyGap + 1000); // The second one. It reports only the first.
    assert(event.kind == Kind::None && !device.flash.saves);
    device.offer(one.sender, one.parts[0]);
    event = device.wait(verifyGap + 1000);
    assert(event.kind == Kind::Run && one.commands == event.text);

    // The last command part under a lower number, which would hide a command.
    std::string early = three.parts[3];
    early[4] = '1';
    std::vector<std::string> parts = three.parts;
    parts.insert(parts.begin(), early);
    Device cut(smallKey);
    event = cut.send(three.sender, parts);
    assert(event.kind == Kind::Run && three.commands == event.text);
}

static void testRandomInput()
{
    // Any mix of parts must keep to its buffers. ASan and UBSan watch.
    uint32_t seed = 1;
    const auto random = [&seed](uint32_t limit) {
        seed = seed * 1664525 + 1013904223;
        return (seed >> 8) % limit;
    };
    static constexpr char kinds[] = "ABCDEFGHIJKLMNOPQRSabcde012345z?";
    Device device(bigKey);
    for (int i = 0; i < 200000; ++i)
    {
        std::string text = "#00" + std::string(1, '0' + random(3)) + kinds[random(sizeof(kinds) - 1)];
        text += random(2) ? std::string(random(4) ? 62 : 56, '!' + random(85)) : "F893000000AT" + std::string(random(53), ' ' + random(95));
        device.offer(random(2) ? "N0CALL" : "K1ABC", text);
        assert(device.receiver->poll(device.now += random(2000), device.clock).kind != Kind::Run);
    }
}

struct Fake final : Executor
{
    std::vector<std::string> ran;
    const char *save = "OK";
    bool good = true;
    unsigned asked = 0;
    bool accept(char *problem, size_t size) override
    {
        ++asked;
        ran.push_back("?");
        if (!good)
            snprintf(problem, size, "digipeater delay out_of_range");
        return good;
    }
    void run(const char *command, char *reply, size_t size) override
    {
        ran.push_back(command);
        const std::string text = command;
        snprintf(reply, size, "%s", text == "AT+SAVECONFIG" ? save : text == "AT+DIM=9" ? "ERR" : text == "AT+LONG?" ? std::string(200, 'L').c_str()
                                    : text == "AT+ODD?" ? "a{b|c~d\r\n" : text.back() == '?' ? "1" : "OK");
    }
};

#define HASH "0123456789ABCDEFGHIJKLMNOPQRSTUV0123456"

static void testCommands()
{
    const auto check = [](const char *commands, const std::string &reply, size_t ran, bool restart = false, const char *save = "OK") {
        Fake fake;
        fake.save = save;
        const Outcome outcome = runCommands(10, commands, fake);
        if (reply != outcome.reply)
            printf("%s: %s\n", commands, outcome.reply);
        assert(outcome.complete == !strstr(outcome.reply, "Failed"));
        assert(reply == outcome.reply && fake.ran.size() == ran + 1 && fake.asked == 1 && outcome.restart == restart && !outcome.refused);
        // A value that is not allowed: nothing is saved, and no restart.
        fake = {};
        fake.good = false;
        const Outcome refused = runCommands(10, commands, fake);
        assert(std::string(refused.reply) == "#00A NOT DONE, digipeater delay out_of_range" && refused.refused);
        assert(!refused.complete && !refused.restart && fake.ran.back() == "?" && fake.asked == 1);
        assert(!std::count(fake.ran.begin(), fake.ran.end(), "AT+SAVECONFIG"));
    };
    check("AT+TRK_LOG=1", "#00A 1/1 OK", 1);
    check("AT+TRK_LOG=1^AT+TRK_LOG?^AT", "#00A 3/3 OK^1^OK", 3);
    check("AT+LONG?^AT", "#00A 2/2 " + std::string(58, 'L'), 2);
    check("AT+ODD?", "#00A 1/1 a.b.c.d..", 1);
    check("AT+SAVECONFIG^AT+RESET", "#00A 2/2 OK^RESTART", 1, true);
    check("AT+RESTART", "#00A 1/1 RESTART", 0, true);
    check("AT+TRIAL=" HASH "^AT+RF_FREQ=433.775^AT", "#00A 2/2 OK^OK", 2);
    {
        // A value that the command itself does not take. Its text may be long.
        Fake fake;
        const Outcome outcome = runCommands(10, "AT+TRK_LOG=1^AT+DIM=9^AT+SAVECONFIG", fake);
        assert(std::string(outcome.reply) == "#00A NOT DONE, ERR: AT+DIM=9" && outcome.refused && !outcome.complete && !outcome.restart);
        assert((fake.ran == std::vector<std::string>{"AT+TRK_LOG=1", "AT+DIM=9"}) && !fake.asked && !outcome.wrote);
    }
    // Nothing of a batch runs if one command is not allowed.
    for (const char *bad : {"AT+SAVECONFIG^AT+TRK_LOG=1", "AT+TRK_LOG=1^AT+SAVECONFIG^AT+TRK_LOG?", "AT+SAVECONFIG^AT", "AT+SAVECONFIG^AT+SAVECONFIG",
                            "AT+TRK_LOG=1^AT+HTTP_PASSWORD=\"x\"", "AT+RESET^AT", "AT^hello", "AT^", "AT^ATX", "^AT", "", "AT+RESET ^AT", "AT+RF_FREQ=433.775", "AT+CONFIRM=001", "AT+NEW_SECRET=x",
                            // The start of a trial: with a command that needs none or ends it, too short, too long, not first, twice, alone.
                            "AT+TRIAL=" HASH "^AT+TRK_LOG=1", "AT+TRIAL=" HASH "^AT+RF_FREQ=433.775^AT+SAVECONFIG",
                            "AT+TRIAL=" HASH "^AT+RF_FREQ=433.775^AT+RESET", "AT+TRIAL=" HASH "0^AT+RF_FREQ=433.775",
                            "AT+TRIAL=000^AT+RF_FREQ=433.775", "AT+RF_FREQ=433.775^AT+TRIAL=" HASH, "AT+TRIAL=" HASH, "AT+TRIAL=" HASH "^",
                            "AT+TRIAL=" HASH "^AT+TRIAL=" HASH "^AT+RF_FREQ=433.775"})
    {
        Fake fake;
        const Outcome outcome = runCommands(1, bad, fake);
        assert(fake.ran.empty() && !outcome.restart && strstr(outcome.reply, " NOT ALLOWED"));
    }
    const std::string many = [] { std::string text = "AT"; while (text.size() + 3 <= commandChars) text += "^AT"; return text; }();
    check(many.c_str(), "#00A 79/79 OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK", 79);
    check("AT+SAVECONFIG^AT+RESET", "#00A 0/2 Failed to Save Configuration", 1, false, "Failed to Save Configuration");

    for (const auto &[command, rule] : scriptRules)
        assert(ruleOf(command) == rule);
    for (const char *bad : {"", "at", "AT ", "ATX", "AT+", "AT+?", "AT+=1", "AT+NEW_SECRET=x", "AT+RESET ", "AT+SAVECONFIG=1", "AT+DIGI_=1",
                            "AT+digi_en=1", "AT+DIGI_EN", "AT+DIGI_EN =1", "AT+EN=1", "AT+DIGI_EN AUTO=1", "AT+DIGI_EN? ", "AT+WIFI_SCAN"})
        assert(ruleOf(bad) == Rule::Refused);
    // Nobody has checked who asks: only what that one may also change, and the time.
    for (const char *open : {"AT", "AT+TIME?", "AT+DIGI_EN?", "AT+RF_FREQ?", "AT+RF1_FREQ?", "AT+RF_MODE?", "AT+RF1_MODE?", "AT+RF_STATUS?", "AT+RF1_STATUS?", "AT+DIGI_AUTO?", "AT+DISP_FLIP=1", "AT+TX_DISPLAY=0", "AT+IGATE_LAT?", "AT+SAVECONFIG", "AT+RESET"})
        assert(ruleOf(open, Source::Plain) == Rule::Run);
    for (const char *closed : {"AT+WIFI0SSID?", "AT+WIFI_AP_SSID?", "AT+HTTP_USERNAME?", "AT+HTTP_PASSWORD?", "AT+MQTT_HOST?", "AT+MQTT_USER?", "AT+WG_PEER_ADDRESS?",
                               "AT+WG_PRIVATE_KEY?", "AT+PPP_APN?", "AT+PPP_PIN?", "AT+BT_PIN?", "AT+WIFI_STATUS?", "AT+HOST_NAME?", "AT+GNSS_TCP_HOST?", "AT+NEW_SECRET?"})
        assert(ruleOf(closed, Source::Plain) == Rule::Refused && ruleOf(closed) == Rule::Run);
    // Only the owner may change what leads to the web pages and to the warning on the display,
    // and how much and how strongly this station sends.
    for (const std::string name : {"WIFI_MODE", "WIFI_POWER", "WIFI0EN", "WIFI1EN", "WIFI2EN", "WIFI3EN", "WIFI4EN",
                                   "CONTRAST", "DIM", "DISP_BRIGHTNESS", "OLED_ENABLE", "OLED_TIMEOUT", "INET2RF", "INET2RFFILTER", "IGATE_FILTER",
                                   "IGATE_INTERVAL", "DIGI_STS_INTERVAL", "TRK_SLOWINTERVAL", "WX_INTERVAL", "TLM0_INFO_INTERVAL", "TLM0_DATA_INTERVAL",
                                   "TRK_EN", "TRK_GPS", "TRK_SMARTBEACON", "TRK_HSPEED", "TRK_LSPEED", "TRK_MINANGLE", "WX_EN", "TLM0_EN",
                                   "IGATE_LOC2RF", "DIGI_LOC2RF", "TRK_LOC2RF", "WX_2RF", "TLM0_2RF",
                                   "RF_EN", "RF1_EN", "RF_POWER", "RF1_POWER", "RF_LNA", "RF1_LNA"})
        for (const char *end : {"=0", "=1", "=255", "=", "?"})
        {
            const std::string command = "AT+" + name + end;
            assert(ruleOf(command.c_str(), Source::Plain) == Rule::Refused && ruleOf(command.c_str()) != Rule::Refused);
            assert(planOf(("AT+TRK_LOG=1^" + command).c_str(), Source::Plain) == Plan::Refused);
        }
    // A radio that receives AIS only would transmit in another mode, and a digipeater repeats.
    for (const char *command : {"AT+DIGI_EN=1", "AT+DIGI_AUTO=1", "AT+DIGI_EN=0^AT+SAVECONFIG"})
        assert(planOf(command, Source::Plain) == Plan::Refused && planOf(command) == Plan::Run);
    for (const char *command : {"AT+RF_MODE=1", "AT+RF1_MODE=1", "AT+RF_MODE=1^AT+RF_BW=125^AT+RF_FREQ=433.775"})
        assert(planOf(command, Source::Plain) == Plan::Refused && planOf((std::string("AT+TRIAL=" HASH "^") + command).c_str()) == Plan::Trial);
    // Control characters in no setting. A message may have other languages.
    const std::string start = "AT+TRIAL=" HASH "^";
    for (const auto &[command, rule] : scriptRules)
        if (rule != Rule::Refused && strchr(command, '='))
            for (int c = 1; c < 256; ++c)
                for (const Source source : {Source::Signed, Source::Plain})
                {
                    const std::string text = (rule == Rule::Trial && source == Source::Signed ? start : "") + command + "a" + char(c) + "b";
                    if (c != separator && (source == Source::Signed || ruleOf(command, source) != Rule::Refused))
                        assert((planOf(text.c_str(), source) == Plan::Refused) == (c < 32 || c == 127));
                }
    // No other command of strangers leads there. A new one has to be looked at.
    for (const auto &[command, rule] : scriptRules)
        if (ruleOf(command, Source::Plain) != Rule::Refused)
            for (const char *part : {"WIFI", "OLED", "BRIGHT", "CONTRAST", "DIM", "PWR", "HTTP", "PASS", "AP_", "INTERVAL", "2RF", "RF_EN=", "RF1_EN=", "POWER", "LNA", "PA_"})
                assert(!strstr(command, part));
    assert(ruleOf("AT+TIME=1", Source::Plain) == Rule::Refused && ruleOf("AT+RF_FREQ=1", Source::Plain) == Rule::Trial);
    assert(ruleOf("AT+TRK_LOG=1") == Rule::Run && ruleOf("AT+RF_FREQ=433.775") == Rule::Trial);
}

// A device with settings in RAM and flash.
struct FakeBoard final : Board
{
    using Settings = std::map<std::string, std::string>;
    Settings flash{{"RF_FREQ", "433.0"}, {"TRK_LOG", "0"}}, ram = flash, radio = flash;
    std::vector<std::string> sent;
    std::string order; // r reply, w write flash, a apply, R restart.
    bool busy = false, radioFree = true, radioWorks = true, flashWorks = true, locked = false;

    void run(const char *command, char *reply, size_t size) override
    {
        const std::string text = command;
        const size_t equals = text.find('=');
        if (text == "AT+SAVECONFIG")
            return (void)snprintf(reply, size, locked || !save() ? "Failed to Save Configuration" : "Configuration Saved");
        const bool bad = text == "AT+RF_BW=9" || text == "AT+DIGI_PATH=9" || text == "AT+DIGI_PATH?";
        assert(equals == std::string::npos || !undo.empty());
        if (equals != std::string::npos && !bad)
            ram[text.substr(3, equals - 3)] = text.substr(equals + 1);
        snprintf(reply, size, bad ? "ERR" : "OK");
    }
    void reply(const char *to, const char *text, bool repeat) override
    {
        assert(strlen(text) <= replyChars && std::string(to) == "N0CALL-7");
        // Once is enough for those whom nobody has checked.
        assert(text[0] == '#' ? repeat || strchr(text, '?') || strstr(text, "WRONG") || strstr(text, "CONFIRMED") : !repeat);
        // No other device takes it for a command.
        assert(strncmp(text, "AT", 2));
        sent.push_back(text);
        order += 'r';
        busy = true;
    }
    bool txIdle() override { return !busy; }
    bool save()
    {
        if (flashWorks)
            flash = ram;
        order += 'w';
        return flashWorks;
    }
    bool lockSettings() override
    {
        assert(!locked);
        before.clear();
        return locked = flash == ram;
    }
    void unlockSettings() override { locked = false; }
    bool update = false;
    bool updateRuns() override
    {
        assert(locked); // Asked before, an update could still begin in between.
        return update;
    }
    bool held = false;
    bool holdUpdates() override { return !(update && !locked) && (held = true); }
    void releaseUpdates() override
    {
        assert(held);
        held = false;
    }
    bool keepSettings() override
    {
        assert(locked && !captured.empty());
        if (flashWorks)
            flash = captured;
        order += 'w';
        locked = !flashWorks;
        return flashWorks;
    }
    bool settingsUntouched() override
    {
        return flash == ram;
    }
    bool captureSettings() override
    {
        if (memoryLeft)
            captured = ram;
        return memoryLeft;
    }
    bool beginBatch() override
    {
        assert(undo.empty());
        if (batchFits)
            undo = ram;
        return batchFits;
    }
    // The rules have one minimum, of 10.
    bool accept(char *problem, size_t size) override
    {
        const auto now = ram.find("DIGI_DELAY"), before = undo.find("DIGI_DELAY");
        if (undo.empty() || now == ram.end() || (before != undo.end() && now->second == before->second) || std::stoi(now->second) >= 10)
            return true;
        snprintf(problem, size, "digipeater delay out_of_range");
        ram = undo;
        return false;
    }
    void undoBatch() override { ram = undo; }
    void endBatch(bool onTrial) override
    {
        if (onTrial)
            before = undo;
        undo.clear();
    }
    void undoTrial(bool inFlash) override
    {
        assert(locked);
        if (!before.empty())
            ram = before;
        before.clear();
        locked = false;
        if (inFlash)
            save();
    }
    Settings captured, undo, before;
    bool memoryLeft = true, batchFits = true;
    // The poll task sets the chip up within a second of a change.
    bool setupEnds = true;
    void follow()
    {
        if (!setupEnds || radio["RF_FREQ"] == ram["RF_FREQ"])
            return;
        radio["RF_FREQ"] = ram["RF_FREQ"];
        order += 'a';
    }
    bool radiosFree() override { return radioFree; }
    Radios radios() override
    {
        if (radio["RF_FREQ"] != ram["RF_FREQ"])
            return Radios::Pending;
        return radioWorks || radio["RF_FREQ"] == flash["RF_FREQ"] ? Radios::Work : Radios::Refused;
    }
    void applyWifi() override {}
    bool marked = false, markWorks = true;
    bool markRestart() override { return marked = markWorks; }
    void unmarkRestart() override { marked = false; }
    std::vector<std::string> reported;
    void ranPlain(const char *from, const char *command, const char *answer) override
    {
        reported.push_back(std::string(from) + " " + command + " " + answer);
    }
    bool restartAfter(uint32_t ms) override
    {
        if (ms && !timerWorks)
            return false;
        timer = ms;
        timerSet = now;
        return true;
    }
    void restart() override
    {
        ram = radio = flash;
        locked = busy = false;
        timer = 0; // Like everything else in RAM.
        order += 'R';
        session = std::make_unique<Session>(*this);
        session->begin(now, marked, restarts++);
        marked = false;
        plainReceiver = {};
    }
    unsigned restarts = 0;
    PlainReceiver plainReceiver;
    // A message in the mode Insecure. Every one has a number of its own.
    Taken plain(const std::string &text, const char *from = "N0CALL-7")
    {
        const Taken taken = plainReceiver.receive(from, text, std::to_string(++number), now);
        for (Event event; (event = plainReceiver.poll(session->ready())).kind != Kind::None;)
            session->handle(event, now);
        return taken;
    }
    // Also waits until the receiver takes the next message.
    std::string ask(const std::string &text)
    {
        while (plain(text) == Taken::Dropped)
            pass(60);
        return sent.empty() ? "" : sent.back();
    }
    unsigned number = 0;
    void batch(uint32_t index, const char *commands, Kind kind = Kind::Run)
    {
        Event event;
        event.kind = kind;
        event.index = index;
        strcpy(event.sender, "N0CALL-7");
        strcpy(event.text, commands);
        strcpy(event.scope, "scope");
        assert(session->readyForSigned());
        session->handle(event, now);
    }
    // As the caller does it: the messages come in from other tasks.
    Taken confirm(const std::string &text, const char *from = "N0CALL-7")
    {
        confirmation.follow(session->confirmable());
        const Taken taken = confirmation.receive(from, text.c_str(), now);
        for (Event event; (event = confirmation.poll()).kind != Kind::None;)
            session->handle(event, now);
        confirmation.follow(session->confirmable());
        return taken;
    }
    Confirmation confirmation;
    // The transmitter sends what waits after 5 seconds.
    void pass(uint32_t seconds, bool transmit = true)
    {
        for (uint32_t i = 1; i <= seconds; ++i)
        {
            busy = busy && !(transmit && i >= 5);
            follow();
            session->poll(now += 1000);
            assert(!timer || now - timerSet < timer); // The session is always first.
        }
    }
    // The task that calls the session hangs. Returns the seconds until the restart.
    uint32_t hang()
    {
        assert(timer);
        const uint32_t start = now;
        now = timerSet + timer;
        restart();
        return (now - start) / 1000;
    }
    uint32_t timer = 0, timerSet = 0; // 0: off.
    bool timerWorks = true;
    std::unique_ptr<Session> session = std::make_unique<Session>(*this);
    uint32_t now = UINT32_MAX - 300000;
};

static std::string trialOf(const std::string &secret, const std::string &commands = "AT+RF_FREQ=433.775")
{
    char hash[trialHashChars + 1];
    hashSecret("scope", secret.c_str(), hash);
    return "AT+TRIAL=" + std::string(hash) + "^" + commands;
}

static void testSession()
{
    const FakeBoard::Settings old = FakeBoard().flash;
    FakeBoard::Settings changed = old;
    changed["RF_FREQ"] = "433.775";
    const std::string secret(secretChars, '7'), start = trialOf(secret), right = "#005!" + secret;
    const char *const trial = start.c_str();
    const auto phase = [](const FakeBoard &board) { return board.session->status(board.now).phase; };
    {
        // Simple answers and a normal batch.
        FakeBoard board;
        board.batch(1, "zBR", Kind::Ask);
        board.batch(1, "", Kind::WrongSignature);
        board.batch(1, "", Kind::NotStored);
        board.batch(1, "", Kind::Expired);
        board.batch(2, "AT+TRK_LOG=1^AT+SAVECONFIG");
        board.batch(3, "AT+HTTP_PASSWORD=x");
        board.batch(4, "AT+CONFIRM=003");
        assert((board.sent == std::vector<std::string>{"#001?zBR", "#001 WRONG SIGNATURE", "#001 NOT STORED", "#001 EXPIRED",
                                                       "#002 2/2 OK^Configuration Saved", "#003 0/1 NOT ALLOWED", "#004 0/1 NOT ALLOWED"}));
        assert(board.flash["TRK_LOG"] == "1" && board.session->ready());
    }
    {
        // A restart waits until the answer has left, and not for ever.
        FakeBoard board;
        board.batch(1, "AT+RESET");
        board.pass(4);
        assert(board.order == "r" && !board.session->ready());
        board.pass(8);
        assert(board.order == "rR" && board.session->ready());
        board.batch(2, "AT+RESET");
        board.pass(replyLimit / 1000 - 1, false);
        assert(board.order == "rRr");
        board.pass(1, false);
        assert(board.order == "rRrR");
    }
    {
        // Not during a firmware update, nor may one begin before the restart.
        FakeBoard board;
        board.update = true;
        board.batch(1, "AT+TRK_LOG=1^AT+RESET");
        assert(board.sent.back() == "#001 NOT DONE, FIRMWARE UPDATE RUNS" && board.ram == old && board.session->ready() && !board.held);
        board.batch(2, "AT+TRK_LOG=1^AT+SAVECONFIG");
        assert(board.sent.back() == "#002 2/2 OK^Configuration Saved" && !board.held);
        board.update = board.flashWorks = false;
        board.batch(3, "AT+SAVECONFIG^AT+RESTART");
        assert(board.sent.back() == "#003 0/2 Failed to Save Configuration" && !board.held && board.session->ready());
        board.batch(4, "AT+RESTART");
        assert(board.sent.back() == "#004 1/1 RESTART" && board.held);
    }
    {
        // Confirmed. The answers go out before and after the change. Flash changes last, and only then.
        FakeBoard board;
        assert(board.confirm(right) == Taken::Dropped && board.sent.back() == "#005 NOT CONFIRMED");
        board.batch(5, trial);
        assert(board.sent.back() == "#005 TRIAL, CONFIRM WITHIN 10 MIN");
        assert(board.radio == old && board.locked);
        board.pass(4);
        assert(board.ram["RF_FREQ"] == "433.0"); // Not before the answer has left.
        // Too early: the owner cannot have seen the new settings work.
        assert(board.confirm(right) == Taken::Dropped && phase(board) == Phase::Announced);
        board.pass(20);
        assert(board.radio["RF_FREQ"] == "433.775" && board.flash == old && board.order == "rrrar");
        assert(board.sent.back() == "#005 1/1 OK" && phase(board) == Phase::OnTrial);
        board.batch(6, "AT+SAVECONFIG");
        assert(board.sent.back() == "#006 0/1 Failed to Save Configuration" && board.flash == old);
        board.batch(7, trialOf("0" + secret.substr(1)).c_str());
        assert(board.sent.back() == "#007 ANOTHER TRIAL IS RUNNING");
        assert(board.confirm("#007!0" + secret.substr(1)) == Taken::Dropped && phase(board) == Phase::OnTrial);
        assert(board.confirm("#006!" + secret) == Taken::Dropped && phase(board) == Phase::OnTrial);
        Event another;
        another.kind = Kind::Confirmed;
        another.index = 4;
        board.session->handle(another, board.now);
        assert(phase(board) == Phase::OnTrial);
        board.pass(300);
        assert(board.confirm(right) == Taken::Yes && board.sent.back() == "#005 CONFIRMED");
        assert(!board.locked && board.flash == changed && board.order.back() == 'r' && phase(board) == Phase::Idle);
        // Any number of repeats changes nothing. The answer comes again, but not without end.
        const size_t before = board.sent.size(), writes = std::count(board.order.begin(), board.order.end(), 'w');
        board.ram["TRK_LOG"] = "1"; // Somebody tries something out later. A repeat must not keep it.
        for (int i = 0; i < 1000; ++i)
            assert(board.confirm(right) == Taken::Yes);
        assert(board.sent.back() == "#005 CONFIRMED" && board.sent.size() - before <= answerLimit);
        assert(board.flash == changed && size_t(std::count(board.order.begin(), board.order.end(), 'w')) == writes);
        board.pass(1000);
        assert(board.order.find('R') == std::string::npos && phase(board) == Phase::Idle);
        // It says nothing about a later trial, also not with the same index.
        board.ram = board.flash;
        const std::string other = "K" + secret.substr(1);
        board.batch(5, trialOf(other).c_str());
        board.pass(20);
        assert(board.confirm(right) == Taken::Dropped && phase(board) == Phase::OnTrial);
        assert(board.confirm("#005!" + other) == Taken::Yes && phase(board) == Phase::Idle);
    }
    {
        // A flood of wrong ones, also with the callsign of the owner, neither ends the trial nor blocks the right one.
        FakeBoard board;
        board.batch(5, trial);
        board.pass(20);
        const size_t before = board.sent.size();
        std::string wrong = right;
        for (int i = 0; i < 20000; ++i)
        {
            char &c = wrong[5 + i % secretChars];
            c = c == 'V' ? '0' : 'V';
            board.now += 20;
            assert(board.confirm(wrong) == Taken::Dropped && phase(board) == Phase::OnTrial);
        }
        assert(board.sent.size() - before == answerLimit && board.sent.back() == "#005 NOT CONFIRMED" && board.locked);
        assert(board.confirm(right) == Taken::Yes && board.sent.back() == "#005 CONFIRMED" && board.flash == changed);
    }
    {
        // Several messages between two polls: a wrong one before or after does not hide the right one.
        for (const bool first : {false, true})
        {
            FakeBoard board;
            board.batch(5, trial);
            board.pass(20);
            board.confirmation.follow(board.session->confirmable());
            const std::string wrong = "#005!" + std::string(secretChars, '8');
            board.confirmation.receive("K1ABC", (first ? wrong : right).c_str(), board.now);
            board.confirmation.receive("K1ABC", (first ? right : wrong).c_str(), board.now);
            const Event event = board.confirmation.poll();
            assert(event.kind == Kind::Confirmed && board.confirmation.poll().kind == Kind::NotConfirmed);
            assert(board.confirmation.poll().kind == Kind::None);
            // It came in time, but the trial has ended meanwhile.
            board.pass(600);
            assert(board.order.back() == 'R');
            board.session->handle(event, board.now);
            assert(board.flash == old && board.ram == old && phase(board) == Phase::Idle);
        }
    }
    for (const bool works : {false, true})
    {
        // Flash fails. The confirmation counts, and the device tries again by itself until the time is over.
        FakeBoard board;
        board.batch(5, trial);
        board.pass(20);
        board.flashWorks = false;
        assert(board.confirm(right) == Taken::Yes && board.sent.back() == "#005 NOT SAVED YET, TRYING AGAIN");
        const size_t sent = board.sent.size();
        board.pass(200);
        assert(board.confirm(right) == Taken::Yes && phase(board) == Phase::Saving && board.locked && board.sent.size() == sent);
        assert(board.flash == old && board.session->status(board.now).secondsLeft < 400);
        board.flashWorks = works;
        board.pass(400);
        assert(board.flash == (works ? changed : old) && (board.order.back() == 'R') == !works);
        assert((board.sent.back() == "#005 CONFIRMED") == works && board.radio == board.flash);
    }
    {
        // A value that is not allowed: the whole batch is undone, whatever else it does. The old one may be a bad one.
        FakeBoard board;
        board.ram["DIGI_DELAY"] = board.flash["DIGI_DELAY"] = "3";
        const FakeBoard::Settings before = board.flash;
        for (const char *bad : {"AT+TRK_LOG=1^AT+DIGI_DELAY=0^AT+SAVECONFIG", "AT+DIGI_DELAY=0", "AT+DIGI_DELAY=9^AT+SAVECONFIG^AT+RESET",
                                "AT+DIGI_DELAY=0^AT+RESET", "AT+DIGI_DELAY=0^AT+TRK_LOG=1^AT+RF_BW=9"})
        {
            if (strstr(bad, "RF_BW")) // It needs a trial.
                board.batch(6, trialOf(secret, bad).c_str());
            else
                board.batch(6, bad);
            board.pass(20);
            assert(board.sent.back() == (strstr(bad, "RF_BW") ? "#006 NOT DONE, ERR: AT+RF_BW=9" : "#006 NOT DONE, digipeater delay out_of_range"));
            assert(board.ram == before && board.flash == before && board.session->ready() && !board.held && !board.locked && !board.timer);
        }
        assert(board.order.find_first_of("wRa") == std::string::npos);
        board.batch(6, "AT+TRK_LOG=1^AT+SAVECONFIG");
        assert(board.sent.back() == "#006 2/2 OK^Configuration Saved" && board.flash["TRK_LOG"] == "1" && board.flash["DIGI_DELAY"] == "3");
        board.batch(6, "AT+DIGI_DELAY=10^AT+SAVECONFIG");
        assert(board.flash["DIGI_DELAY"] == "10");
        // Without the copy nothing could be undone.
        board.batchFits = false;
        board.batch(6, "AT+TRK_LOG=0^AT+SAVECONFIG^AT+RESET");
        assert(board.sent.back() == "#006 NOT DONE, NO MEMORY" && board.flash["TRK_LOG"] == "1" && !board.held && board.session->ready());
    }
    // Without a confirmation the old values return after 10 minutes, and after a power cut at any time.
    for (uint32_t cut = 0; cut <= 700; ++cut)
    {
        FakeBoard board;
        board.batch(5, trial);
        board.pass(cut);
        const bool returned = board.order.back() == 'R';
        assert(board.flash == old && returned == (cut >= 609) && (returned || cut < 8 || board.radio == changed));
        board.restart();
        assert(board.radio == old && board.ram == old && !board.locked);
    }
    {
        // Something is only in RAM. A trial would lose it or keep it, so it does not start.
        FakeBoard board;
        board.ram["TRK_LOG"] = "1";
        board.batch(5, trial);
        board.pass(100);
        assert(board.sent.back() == "#005 NOT STARTED, UNSAVED SETTINGS, SEND AT+RESET" && board.sent.size() == 1);
        assert(board.flash == old && board.ram["TRK_LOG"] == "1" && board.radio == old && !board.locked && board.session->ready());
        board.batch(6, "AT+SAVECONFIG");
        board.batch(7, trial);
        assert(board.sent.back() == "#007 TRIAL, CONFIRM WITHIN 10 MIN");
    }
    for (const bool works : {false, true})
    {
        // A command that fails: nothing has changed. A radio that refuses the settings: a restart brings the old ones.
        FakeBoard board;
        board.radioWorks = works;
        board.batch(5, works ? trialOf(secret, "AT+RF_FREQ=433.775^AT+RF_BW=9^AT").c_str() : trial);
        board.pass(8);
        assert(board.sent.back() == (works ? "#005 NOT DONE, ERR: AT+RF_BW=9" : "#005 RADIO REFUSED THE SETTINGS"));
        assert(board.session->ready() == works && board.locked != works && board.order.back() == 'r' && board.confirm(right) == Taken::Dropped);
        assert((board.radio == old) == works && (board.ram == old) == works && (board.timer == 0) == works);
        board.pass(12);
        assert((board.order.back() == 'R') != works && board.radio == old && board.ram == old && board.flash == old);
    }
    {
        // The setup does not end. The time that the device sleeps does not count.
        FakeBoard board;
        board.setupEnds = false;
        board.batch(5, trial);
        board.pass(10);
        assert(phase(board) == Phase::Applying && board.ram == changed && !board.session->ready() && board.confirm(right) == Taken::Dropped);
        board.timerSet += 3600000;
        board.now += 3600000;
        board.pass(40);
        assert(phase(board) == Phase::Applying && board.sent.size() == 2);
        board.pass(20, false);
        assert(board.sent.back() == "#005 RADIO REFUSED THE SETTINGS" && phase(board) == Phase::Restarting);
        board.pass(60, false);
        assert(board.order.back() == 'R' && board.ram == old);
    }
    {
        // Somebody sets the old values before the setup. The trial goes on, and the radio has what is in use.
        FakeBoard board;
        board.batch(5, trial);
        board.pass(7);
        assert(phase(board) == Phase::Applying && board.ram == changed && board.radio == old);
        board.ram = old;
        board.pass(599);
        assert(phase(board) == Phase::OnTrial && board.radio == old);
        assert(board.confirm(right) == Taken::Yes && board.flash == changed && board.ram == old && board.radio == board.ram);
    }
    {
        // The radio stays busy: a retry, and then nothing changes.
        FakeBoard board;
        board.radioFree = false;
        board.batch(5, trial);
        board.pass(60);
        assert(phase(board) == Phase::Announced && board.ram == old);
        board.pass(60);
        assert(board.sent.back() == "#005 RADIO BUSY" && board.session->ready() && !board.locked && board.ram == old);
        assert(board.confirm(right) == Taken::Dropped);
        board.radioFree = true;
        board.batch(6, trial);
        board.pass(20);
        assert(board.radio == changed);
        // A restart during a trial ends it.
        board.batch(7, "AT+RESET");
        board.pass(20);
        assert(board.order.back() == 'R' && board.radio == old);
    }
}

// The limits of what nobody has signed, also when the clock of the device starts again at 0.
static void testAllowance()
{
    for (const uint32_t start : {0u, 1000u, UINT32_MAX - 90000})
    {
        Allowance three(3, 60000);
        for (int i = 0; i < 3; ++i)
        {
            assert(!three.wait(start));
            three.take();
        }
        assert(three.wait(start) == 60000 && three.wait(start + 59999) == 1 && !three.wait(start + 60000));
        three.take();
        assert(three.wait(start + 60001) == 59999);
        three.giveBack();
        assert(!three.wait(start + 60001));
        // It never holds more than at the beginning.
        for (int i = 0; i < 5; ++i)
            three.giveBack();
        const uint32_t later = start + 100 * 60000;
        for (int i = 0; i < 3; ++i)
        {
            assert(!three.wait(later));
            three.take();
        }
        assert(three.wait(later) == 60000);
        three.empty(later + 5000);
        assert(three.wait(later + 5000) == 60000);
    }
}

static void testPlainReceiver()
{
    const auto take = [](PlainReceiver &receiver, const char *text, const char *number, uint32_t now, const char *from = "N0CALL-7") {
        const Taken taken = receiver.receive(from, text, number, now);
        const Event event = receiver.poll(true);
        assert(event.kind == Kind::None || event.source == Source::Plain);
        return std::make_pair(taken, event.kind == Kind::Run ? std::string(event.text) : event.kind == Kind::Confirmed ? "!" + std::to_string(event.index) : "");
    };
    using Result = std::pair<Taken, std::string>;
    // What starts with AT is not always a command.
    for (const char *chat : {"", "A", "ATTENTION", "AT 5 pm", "ATE", "at+rf_freq?", " AT", "#00AAT+X", "AT!", "AT!x", "AT!12", "AT!A", "Hello AT+X?"})
    {
        PlainReceiver receiver;
        assert(take(receiver, chat, "1", 0) == Result(Taken::Chat, ""));
    }
    {
        PlainReceiver receiver;
        assert(take(receiver, "AT  ", "", 0) == Result(Taken::Yes, "AT"));
        assert(take(receiver, "AT+DIM?^AT", "2", 0) == Result(Taken::Yes, "AT+DIM?^AT"));
        assert(take(receiver, "AT!7 ", "3", 0) == Result(Taken::Yes, "!7"));
        const std::string longest = "AT+TITLE=" + std::string(replyChars - 9, 'x');
        assert(take(receiver, longest.c_str(), "4", 0) == Result(Taken::Yes, longest));
        assert(take(receiver, (longest + "x").c_str(), "5", 0).first == Taken::Chat);
        assert(take(receiver, "AT", "5", 0, "TOOLONGCALL").first == Taken::Chat);
    }
    {
        // Heard twice it runs once. Another sender, text or number makes it another message.
        PlainReceiver receiver;
        assert(take(receiver, "AT+DIM=1", "12", 0) == Result(Taken::Yes, "AT+DIM=1"));
        for (const uint32_t later : {1u, 30000u, numberedRepeat - 1})
            for (const char *from : {"N0CALL-7", "n0call-7"})
                assert(take(receiver, "AT+DIM=1", "12", later, from) == Result(Taken::Yes, ""));
        assert(take(receiver, "AT+DIM=1", "13", 5000).second == "AT+DIM=1" && take(receiver, "AT+DIM=2", "12", 5000).second == "AT+DIM=2");
        assert(take(receiver, "AT+DIM=1", "12", 5000, "N0CALL-8").second == "AT+DIM=1");
        assert(take(receiver, "AT+DIM=1", "12", numberedRepeat).second == "AT+DIM=1");
        // Without a number a person may ask again a little later.
        assert(take(receiver, "AT+DIM?", "", numberedRepeat).second == "AT+DIM?");
        assert(take(receiver, "AT+DIM?", "", numberedRepeat + unnumberedRepeat - 1) == Result(Taken::Yes, ""));
        assert(take(receiver, "AT+DIM?", "", numberedRepeat + unnumberedRepeat).second == "AT+DIM?");
    }
    {
        // A flood: what is over the limit gets no ACK and does not run, and nobody is forgotten because of it.
        PlainReceiver receiver;
        unsigned ran = 0;
        for (uint32_t now = 0; now < 60 * 60000; now += 1000)
        {
            const auto [taken, text] = take(receiver, "AT", std::to_string(now).c_str(), now);
            assert((taken == Taken::Yes) == !text.empty());
            ran += !text.empty();
            if (ran == 1)
                assert(take(receiver, "AT", "0", now) == Result(Taken::Yes, ""));
        }
        assert(ran == plainBurst + 29);
        std::vector<std::pair<uint32_t, uint32_t>> all; // Number and time.
        receiver = {};
        for (uint32_t now = 0; now < 60 * 60000; now += 1000)
        {
            if (!take(receiver, "AT", std::to_string(now).c_str(), now).second.empty())
                all.push_back({now, now});
            for (const auto &[number, at] : all)
                if (now - at < numberedRepeat)
                    assert(take(receiver, "AT", std::to_string(number).c_str(), now) == Result(Taken::Yes, ""));
        }
    }
    {
        // While the device cannot run it, a command waits and a confirmation does not.
        PlainReceiver receiver;
        assert(receiver.receive("N0CALL-7", "AT", "1", 0) == Taken::Yes && receiver.poll(false).kind == Kind::None);
        assert(receiver.receive("N0CALL-7", "AT!1", "2", 0) == Taken::Dropped); // Its sender tries again.
        assert(receiver.poll(true).kind == Kind::Run && receiver.poll(true).kind == Kind::None);
        assert(receiver.receive("N0CALL-7", "AT!1", "2", 0) == Taken::Yes && receiver.poll(false).kind == Kind::Confirmed);
    }
}

static void testPlainSession()
{
    const FakeBoard::Settings old = FakeBoard().flash;
    const auto phase = [](const FakeBoard &board) { return board.session->status(board.now).phase; };
    const auto count = [](const FakeBoard &board, char what) { return std::count(board.order.begin(), board.order.end(), what); };
    {
        FakeBoard board;
        assert(board.ask("AT+TRK_LOG=1^AT+TRK_LOG?") == "2/2 OK^OK" && board.ram["TRK_LOG"] == "1" && board.flash == old);
        assert(board.ask("AT+SAVECONFIG") == "1/1 Configuration Saved" && board.flash["TRK_LOG"] == "1");
        assert((board.reported == std::vector<std::string>{"N0CALL-7 AT+TRK_LOG=1 OK", "N0CALL-7 AT+TRK_LOG? OK", "N0CALL-7 AT+SAVECONFIG Configuration Saved"}));
        board.batch(1, "AT+TRK_LOG=1");
        assert(board.reported.size() == 3); // Only what nobody has signed.
        // The same list as for signed ones, and never a part of a message with something else in it.
        for (const char *bad : {"AT+MQTT_USER?", "AT+TRK_LOG=0^AT+WIFI0SSID?", "AT+HTTP_PASSWORD=x", "AT+WIFI_SSID=x", "AT+DIGI_MYCALL=x", "AT+AT_CMD_MSG=0", "AT+TRK_LOG=0^AT+HTTP_PASSWORD=x",
                                "AT+RESET^AT", "AT+RF_FREQ=433.775^AT+SAVECONFIG", "AT+SAVECONFIG^AT+SAVECONFIG", "AT^", "AT+TRIAL=1^AT+RF_FREQ=433.775"})
            assert(board.ask(bad).find(" NOT ALLOWED") != std::string::npos && board.ram == board.flash && board.flash["TRK_LOG"] == "1");
        assert(board.ask(("AT+TRIAL=" HASH "^AT+RF_FREQ=1")).find("NOT ALLOWED") != std::string::npos && phase(board) == Phase::Idle);
        assert(board.reported.size() == 3);
        assert(board.ask("AT+RESET") == "1/1 RESTART" && board.reported.back() == "N0CALL-7 AT+RESET RESTART");
    }
    {
        // A trial. The number in the answer keeps it, and only while the new settings are in use.
        FakeBoard board;
        board.session->begin(board.now, false, 6);
        assert(board.ask("AT!7") == "NOT CONFIRMED");
        assert(board.ask("AT+RF_FREQ=433.775") == "TRIAL, CONFIRM WITH AT!7 WITHIN 10 MIN" && phase(board) == Phase::Announced);
        assert(board.plain("AT!7") == Taken::Yes && board.sent.back() == "NOT CONFIRMED" && phase(board) == Phase::Announced);
        board.pass(20);
        assert(board.sent.back() == "CONFIRM WITH AT!7: 1/1 OK" && phase(board) == Phase::OnTrial && board.radio["RF_FREQ"] == "433.775");
        assert(board.flash == old && board.locked && !board.session->confirmable());
        assert(board.reported == std::vector<std::string>{"N0CALL-7 AT+RF_FREQ=433.775 OK"});
        assert(board.session->status(board.now).source == Source::Plain && board.session->status(board.now).index == 7);
        assert(board.ask("AT!8") == "NOT CONFIRMED" && phase(board) == Phase::OnTrial);
        assert(board.confirm("#007!" + std::string(secretChars, '0')) == Taken::Dropped && phase(board) == Phase::OnTrial);
        assert(board.ask("AT!7") == "CONFIRMED" && phase(board) == Phase::Idle && board.flash["RF_FREQ"] == "433.775" && !board.locked);
        assert(board.ask("AT!7") == "CONFIRMED" && count(board, 'w') == 1 && !count(board, 'R'));
        // It restarted nothing, so the next trial may start at once.
        assert(board.ask("AT+RF_FREQ=433.5") == "TRIAL, CONFIRM WITH AT!8 WITHIN 10 MIN");
        board.pass(20);
        assert(board.ask("AT!7") == "NOT CONFIRMED");
        // Nobody confirms. The old settings return, and after that the next trial has to wait.
        board.pass(600);
        assert(count(board, 'R') == 1 && board.radio["RF_FREQ"] == "433.775" && phase(board) == Phase::Idle);
        assert(board.ask("AT+RF_FREQ=433.5").find("NOT DONE, TRY AGAIN IN ") == 0 && board.radio["RF_FREQ"] == "433.775");
    }
    {
        // The number of a plain trial does not confirm a signed one.
        FakeBoard board;
        const std::string secret(secretChars, '7');
        board.batch(5, trialOf(secret).c_str());
        board.pass(20);
        assert(board.ask("AT!5") == "NOT CONFIRMED" && phase(board) == Phase::OnTrial);
        assert(board.ask("AT+RF_FREQ=1") == "ANOTHER TRIAL IS RUNNING");
        // Nor does a restart without a signature end it. That uses up no restart and runs nothing.
        const auto before = board.ram;
        for (const char *restart : {"AT+RESET", "AT+TRK_LOG=1^AT+RESTART"})
            assert(board.ask(restart) == "ANOTHER TRIAL IS RUNNING" && phase(board) == Phase::OnTrial && board.ram == before && !board.marked && !board.held);
        assert(board.confirm("#005!" + secret) == Taken::Yes && board.sent.back() == "#005 CONFIRMED");
        assert(board.ask("AT+RESET") == "1/1 RESTART");
    }
    {
        // It is not refused in a plain trial, which it ends.
        FakeBoard board;
        board.ask("AT+RF_FREQ=433.775");
        board.pass(20);
        assert(phase(board) == Phase::OnTrial && board.ask("AT+RESET").find("ANOTHER") == std::string::npos);
    }
    {
        // What did not happen does not count.
        FakeBoard board;
        for (int i = 0; i < 8; ++i)
        {
            assert(board.ask("AT+TRK_LOG=1^AT+DIGI_BCN=1^AT+DIGI_DELAY=0^AT+SAVECONFIG") == "NOT DONE, digipeater delay out_of_range");
            assert(board.reported.back() == "N0CALL-7 all of them UNDONE" && board.ram == old && board.flash == old);
            assert(board.ask("AT+DIGI_DELAY=0^AT+RESET") == "NOT DONE, digipeater delay out_of_range" && !board.marked && !board.held);
        }
        for (const char *bad : {"AT+TRK_LOG=1^AT+RF_BW=9", "AT+RF_FREQ=433.5^AT+RF_BW=9"})
        {
            board.ask(bad);
            board.pass(20);
            assert(board.sent.back() == "NOT DONE, ERR: AT+RF_BW=9" && board.reported.back() == "N0CALL-7 all of them UNDONE");
            assert(board.ram == old && board.flash == old && board.radio == old && phase(board) == Phase::Idle);
        }
        board.batch(9, "AT+TRK_LOG=1^AT+DIGI_PATH=9^AT+SAVECONFIG");
        assert(board.sent.back() == "#009 NOT DONE, ERR: AT+DIGI_PATH=9" && board.ram == old && board.flash == old);
        board.update = true;
        for (int i = 0; i < 5; ++i)
            assert(board.ask("AT+RF_FREQ=433.775") == "NOT STARTED, FIRMWARE UPDATE RUNS" && !board.locked);
        board.update = false;
        board.radioFree = false;
        for (int i = 0; i < 5; ++i)
        {
            assert(board.ask("AT+RF_FREQ=433.775").find("TRIAL") == 0);
            board.pass(130);
            assert(board.sent.back() == "RADIO BUSY" && phase(board) == Phase::Idle);
        }
    }
    {
        // Somebody tries to wear out the device for ten days, with everything that is allowed.
        FakeBoard board;
        board.now = 0;
        board.session->begin(0, false, 0);
        const uint32_t days = 10, start = board.now;
        uint32_t lastStart = 0;
        long restarts = 0;
        for (unsigned i = 0; board.now - start < days * 24 * 3600000; ++i)
        {
            board.plain(std::vector<std::string>{"AT+SAVECONFIG", "AT+RESET", "AT+RF_FREQ=433." + std::to_string(i), "AT+TRK_LOG=1^AT+SAVECONFIG^AT+RESET", "AT!1", "AT!2"}[i % 6]);
            board.pass(30);
            if (count(board, 'R') != restarts)
            {
                assert(++restarts == count(board, 'R'));
                assert(restarts == 1 || board.now - lastStart >= restartGap);
                lastStart = board.now;
            }
        }
        printf("Ten days of abuse: %ld restarts, %ld writes, %ld answers\n", restarts, long(count(board, 'w')), long(board.sent.size()));
        assert(restarts <= long(days * 24 + 1) && count(board, 'w') <= long(writeBurst + days * 24 * 3));
    }
}

// One command fails: nothing of the batch stays, wherever it is, and also while a trial runs.
static void testFailedCommand()
{
    const std::string secret(secretChars, '7');
    for (const Source source : {Source::Signed, Source::Plain})
        for (const bool onTrial : {false, true})
        {
            FakeBoard board;
            if (onTrial)
            {
                board.batch(5, trialOf(secret).c_str());
                board.pass(20);
            }
            const FakeBoard::Settings ram = board.ram, flash = board.flash;
            const std::string start = source == Source::Signed ? "#006 NOT DONE, " : "NOT DONE, ";
            const auto fails = [&](std::string text, const char *why) {
                // A stranger may not ask for a restart in the trial of the owner.
                const size_t restart = text.rfind("^AT+RESET");
                if (source == Source::Plain && onTrial && restart != std::string::npos)
                    text.resize(restart);
                const char *const commands = text.c_str();
                board.order.clear();
                board.reported.clear();
                if (source == Source::Signed)
                    board.batch(6, commands);
                else
                    board.ask(commands);
                assert(board.sent.back() == start + why && board.ram == ram && board.flash == flash);
                assert(source == Source::Signed ? board.reported.empty() : board.reported.back() == "N0CALL-7 all of them UNDONE");
                assert(!board.held && board.marked == false && board.session->ready() && board.locked == onTrial);
                board.pass(20);
                assert(board.ram == ram && board.order.find_first_of("aR") == std::string::npos);
            };
            for (const char *bad : {"AT+DIGI_PATH=9^AT+TRK_LOG=1^AT+SAVECONFIG^AT+RESET", "AT+TRK_LOG=1^AT+DIGI_PATH=9^AT+DIGI_BCN=1^AT+SAVECONFIG^AT+RESET", "AT+TRK_LOG=1^AT+DIGI_PATH=9"})
                fails(bad, "ERR: AT+DIGI_PATH=9");
            fails("AT+TRK_LOG=1^AT+DIGI_PATH?^AT+DIGI_BCN=1^AT+SAVECONFIG", "ERR: AT+DIGI_PATH?");
            // The save itself, with everything before it done.
            board.flashWorks = false;
            for (const char *bad : {"AT+TRK_LOG=1^AT+SAVECONFIG", "AT+TRK_LOG=1^AT+SAVECONFIG^AT+RESET"})
                fails(bad, "Failed to Save Configuration");
            // It may have written, so it counts for a stranger.
            if (source == Source::Plain)
            {
                board.ask("AT+TRK_LOG=1^AT+SAVECONFIG");
                assert(board.ask("AT+TRK_LOG=1^AT+SAVECONFIG").find("NOT DONE, TRY AGAIN IN ") == 0);
            }
            board.flashWorks = true;
            if (onTrial)
            {
                assert(board.confirm("#005!" + secret) == Taken::Yes);
                assert(board.sent.back() == "#005 CONFIRMED" && board.flash["RF_FREQ"] == "433.775" && board.flash["TRK_LOG"] == "0");
            }
        }
    // A question alone has changed nothing.
    FakeBoard board;
    board.batch(6, "AT+TRK_LOG?^AT+DIGI_PATH?^AT");
    assert(board.sent.back() == "#006 1/3 OK^ERR");
}

// Off, a save or an update on the web page: the owner does not wait for a stranger.
static void testOwner()
{
    const FakeBoard::Settings old = FakeBoard().flash;
    const auto phase = [](const FakeBoard &board) { return board.session->status(board.now).phase; };
    const auto ended = [&](FakeBoard &board) {
        board.session->endPlainTrial(board.now);
        assert(phase(board) == Phase::Idle && board.session->status(board.now).cause == Cause::EndedByOwner);
        assert(board.ram == old && board.flash == old && !board.locked && !board.timer && !board.marked && board.session->ready());
        const size_t sent = board.sent.size();
        board.pass(700);
        assert(board.radio == old && board.sent.size() == sent && board.order.find('R') == std::string::npos);
        assert(board.ask("AT!1") == "NOT CONFIRMED" && board.flash == old);
        // The stranger has used up the trial.
        assert(board.ask("AT+RF_FREQ=433.5").find("NOT DONE, TRY AGAIN IN ") == 0);
        assert(board.save() && board.flash == old);
    };
    // Announced, on trial, and at the last moment.
    for (const uint32_t passed : {0u, 3u, 20u, 600u})
    {
        FakeBoard board;
        board.session->begin(board.now, false, 0);
        assert(board.ask("AT+RF_FREQ=433.775").find("TRIAL") == 0);
        board.pass(passed);
        assert(phase(board) == (passed < 10 ? Phase::Announced : Phase::OnTrial) && board.locked && (board.ram == old) == (passed < 10));
        ended(board);
    }
    {
        // The chip is not set up yet. Then it refuses, and the restart waits for the answer.
        FakeBoard board;
        board.setupEnds = false;
        board.ask("AT+RF_FREQ=433.775");
        board.pass(10);
        assert(phase(board) == Phase::Applying);
        board.setupEnds = true;
        ended(board);
        FakeBoard other;
        other.radioWorks = false;
        other.ask("AT+RF_FREQ=433.775");
        other.pass(8);
        assert(phase(other) == Phase::Restarting);
        other.radioWorks = true;
        ended(other);
    }
    {
        // Confirmed by a stranger, but the flash fails: it may have the new settings.
        FakeBoard board;
        board.session->begin(board.now, false, 0);
        board.ask("AT+RF_FREQ=433.775");
        board.pass(20);
        board.flashWorks = false;
        board.plain("AT!1");
        assert(phase(board) == Phase::Saving);
        board.flash["RF_FREQ"] = "damaged";
        board.flashWorks = true;
        ended(board);
    }
    {
        // A signed restart ends the trial. It is still due, and nothing may update before it.
        FakeBoard board;
        board.ask("AT+RF_FREQ=433.775");
        board.pass(300);
        assert(board.ask("AT+RESET").find("NOT DONE, TRY AGAIN") == 0);
        board.batch(6, "AT+RESET");
        for (int i = 0; i < 2; ++i)
        {
            assert(phase(board) == Phase::Restarting && board.held && !board.marked && board.ram == old && !board.locked && !board.timer);
            assert(!board.session->readyForSigned());
            board.session->endPlainTrial(board.now);
        }
        board.pass(10);
        assert(board.order.back() == 'R' && board.radio == old);
    }
    // A signed batch ends it too, whatever the trial does just now: announced, not set up yet,
    // running, saving, and before its restart. Neither waits, nor is a signature lost.
    const std::string secret(secretChars, '7'), trial = trialOf(secret);
    for (const Phase when : {Phase::Announced, Phase::Applying, Phase::OnTrial, Phase::Saving, Phase::Restarting})
        for (const std::string &commands : {trial, std::string("AT+TRK_LOG=1"), std::string("AT+TRK_LOG=1^AT+SAVECONFIG"), std::string("AT+SAVECONFIG"),
                                            std::string("AT+RESET"), std::string("AT+TRK_LOG?"), std::string("AT+HTTP_PASSWORD=x")})
        {
            FakeBoard board;
            board.session->begin(board.now, false, 0);
            board.setupEnds = when != Phase::Applying;
            board.radioWorks = when != Phase::Restarting;
            board.ask("AT+RF_FREQ=433.5");
            board.pass(when == Phase::Announced ? 0 : when == Phase::Restarting ? 8 : 20);
            if (when == Phase::Saving)
            {
                board.flashWorks = false;
                board.plain("AT!1");
                board.flashWorks = true;
            }
            assert(phase(board) == when && board.session->status(board.now).source == Source::Plain);
            board.setupEnds = board.radioWorks = true;
            board.batch(5, commands.c_str());
            if (commands == trial)
            {
                assert(board.sent.back().find("#005 TRIAL, CONFIRM WITHIN") == 0 && board.ram == old && board.locked && !board.marked);
                board.pass(20);
                assert(phase(board) == Phase::OnTrial && board.plain("AT!1") == Taken::Yes && board.sent.back() == "NOT CONFIRMED");
                assert(board.confirm("#005!" + secret) == Taken::Yes && board.sent.back() == "#005 CONFIRMED");
                assert(board.flash["RF_FREQ"] == "433.775" && board.ram == board.flash && !board.locked && !board.timer);
            }
            else if (commands == "AT+TRK_LOG?" || commands == "AT+HTTP_PASSWORD=x")
                assert(phase(board) == when && board.marked && board.locked && board.sent.back().find("#005 ") == 0);
            else
            {
                FakeBoard::Settings now = old;
                now["TRK_LOG"] = commands[3] == 'T' ? "1" : "0";
                assert(board.ram == now && !board.locked && !board.timer && !board.marked && board.sent.back().find("#005 NOT") == std::string::npos);
                assert(board.flash == (commands == "AT+TRK_LOG=1" ? old : now));
                assert(phase(board) == (commands == "AT+RESET" ? Phase::Restarting : Phase::Idle));
                board.pass(700);
                assert((board.order.find('R') != std::string::npos) == (commands == "AT+RESET"));
            }
        }
    {
        // Not without a trial, and not a signed one, which is the owner's own.
        FakeBoard board;
        board.session->endPlainTrial(board.now);
        assert(phase(board) == Phase::Idle && board.session->status(board.now).cause == Cause::Initial && board.order.empty());
        board.ask("AT+RF_FREQ=433.775");
        board.pass(20);
        board.session->endPlainTrial(board.now);
        board.batch(5, trial.c_str());
        for (const uint32_t passed : {0u, 20u})
        {
            board.pass(passed);
            board.session->endPlainTrial(board.now);
            assert(board.locked && board.timer && phase(board) == (passed ? Phase::OnTrial : Phase::Announced));
        }
        assert(board.confirm("#005!" + secret) == Taken::Yes && board.sent.back() == "#005 CONFIRMED" && board.flash["RF_FREQ"] == "433.775");
        board.session->endPlainTrial(board.now);
        assert(board.ram == board.flash && board.flash["RF_FREQ"] == "433.775");
    }
}

// The script and the device must agree about the secret of a real batch.
// What somebody else changes in RAM meanwhile is not signed, so it is not saved.
static void testForeignEdits()
{
    const std::string secret(secretChars, '7'), start = trialOf(secret), right = "#005!" + secret;
    const FakeBoard::Settings old = FakeBoard().flash;
    {
        FakeBoard board;
        board.batch(5, start.c_str());
        board.pass(20);
        board.ram["TRK_LOG"] = "1";
        assert(board.confirm(right) == Taken::Yes && board.sent.back() == "#005 CONFIRMED");
        assert(board.flash["RF_FREQ"] == "433.775" && board.flash["TRK_LOG"] == "0" && board.ram["TRK_LOG"] == "1");
    }
    {
        // Between the announcement and the change: there is no way to tell them apart.
        FakeBoard board;
        board.batch(5, start.c_str());
        board.pass(3);
        board.ram["TRK_LOG"] = "1";
        board.pass(10);
        assert(board.sent.back() == "#005 NOT STARTED, UNSAVED SETTINGS, SEND AT+RESET");
        assert(board.flash == old && board.radio == old && !board.locked && !board.timer && board.session->ready());
    }
    // No room for the copy: nothing changes.
    FakeBoard board;
    board.memoryLeft = false;
    board.batch(5, start.c_str());
    board.pass(20);
    assert(board.sent.back() == "#005 NOT DONE, NO MEMORY" && board.radio == old && board.ram == old);
    assert(board.order == "rr" && !board.locked && !board.timer && board.session->ready());
}

// Whatever the new settings do to the task: the old ones come back.
static void testHangingTask()
{
    const std::string secret(secretChars, '7'), start = trialOf(secret), right = "#005!" + secret;
    const FakeBoard::Settings old = FakeBoard().flash;
    const auto phase = [](const FakeBoard &board) { return board.session->status(board.now).phase; };
    for (const uint32_t passed : {0u, 5u, 8u, 300u, 606u})
    {
        FakeBoard board;
        assert(!board.timer);
        board.batch(5, start.c_str());
        board.pass(passed);
        const bool changed = passed > 7;
        assert((phase(board) == Phase::OnTrial) == changed && (board.radio == old) != changed);
        const uint32_t total = passed + board.hang();
        assert(board.radio == old && board.flash == old && !board.timer && total <= (changed ? 8 + 660 : 180));
        assert(!changed || total >= 7 + trialTime / 1000);
    }
    {
        // It must not end what has ended: confirmed, given up, refused or restarted.
        FakeBoard board;
        board.batch(5, start.c_str());
        board.pass(8);
        board.flashWorks = false;
        assert(board.confirm(right) == Taken::Yes && phase(board) == Phase::Saving && board.timer);
        board.flashWorks = true;
        board.pass(30);
        assert(phase(board) == Phase::Idle && !board.timer);
        board.radioFree = false;
        board.batch(6, start.c_str());
        board.pass(120);
        assert(board.sent.back() == "#006 RADIO BUSY" && !board.timer);
        board.ram["TRK_LOG"] = "1";
        board.batch(7, start.c_str());
        assert(board.sent.back().find("#007 NOT STARTED") == 0 && !board.timer);
        board.batch(8, "AT+RESET");
        assert(!board.timer);
    }
    // Without the timer there is no trial.
    FakeBoard board;
    board.timerWorks = false;
    board.batch(5, start.c_str());
    assert(board.sent.back() == "#005 NOT STARTED, NO MEMORY" && !board.locked && phase(board) == Phase::Idle);
}

static void testConfirmation()
{
    std::vector<std::string> parts;
    for (const char *line = trialPackets; *line; line = strchr(line, '\n') + 1)
        parts.push_back(std::string(strstr(line, "::") + 12, strchr(line, '\n')));
    Device device(lossKey);
    const Event event = device.send("N0CALL-7", parts);
    assert(event.kind == Kind::Run && planOf(event.text) == Plan::Trial);
    uint32_t index;
    const char *secret;
    assert(readConfirmation(trialConfirm, index, secret) && index == event.index);
    char hash[trialHashChars + 1];
    hashSecret(event.scope, secret, hash);
    assert(!strncmp(hash, trialHash(event.text), trialHashChars));

    // Any other key, device or index gives another hash. So does any other secret.
    for (size_t i = 0; event.scope[i]; ++i)
    {
        std::string scope = event.scope;
        scope[i] ^= 1;
        hashSecret(scope.c_str(), secret, hash);
        assert(strncmp(hash, trialHash(event.text), trialHashChars));
    }
    Trial trial;
    trial.index = index;
    strcpy(trial.scope, event.scope);
    memcpy(trial.hash, trialHash(event.text), trialHashChars);
    Confirmation confirmation;
    confirmation.follow(&trial);
    for (size_t i = 0; i < secretChars; ++i)
        for (const char c : std::string(base32Digits))
        {
            std::string text = trialConfirm;
            const bool same = text[5 + i] == c;
            text[5 + i] = c;
            assert(confirmation.receive("N0CALL-7", text.c_str(), 0) == (same ? Taken::Yes : Taken::Dropped));
        }
    // Every character of the hash counts.
    for (size_t i = 0; i < trialHashChars; ++i)
    {
        Trial other = trial;
        other.hash[i] = other.hash[i] == '0' ? '1' : '0';
        confirmation.follow(&other);
        assert(confirmation.receive("N0CALL-7", trialConfirm, 0) == Taken::Dropped);
    }
    confirmation.follow(&trial);
    confirmation.follow(nullptr);
    assert(confirmation.receive("N0CALL-7", trialConfirm, 0) == Taken::Dropped);
    // Everything else is chat, or a part of a batch.
    const std::string text = trialConfirm;
    for (const std::string &other : {std::string(), std::string("#"), std::string("#001"), std::string("#001!"), text.substr(0, text.size() - 1),
                                     text + "0", text + " ", "#00w" + text.substr(4), "#001 " + text.substr(5), "#001!w" + text.substr(6)})
        assert(confirmation.receive("N0CALL-7", other.c_str(), 0) == Taken::Chat);
    assert(device.take("N0CALL-7", text) == Taken::Chat && confirmation.receive("N0CALL-7", parts[0].c_str(), 0) == Taken::Chat);
}

static std::string join(const std::vector<std::string> &lines, const char *end = "\n")
{
    std::string text;
    for (const auto &line : lines)
        text += line + end;
    return text;
}

static void testPaste()
{
    BatchSender sender;
    unsigned line = 0;
    const auto load = [&](const std::string &text, const char *target = "N0CALL-10", const char *mycall = "N0CALL-7") {
        const BatchSender::Progress before = sender.progress(0);
        const PasteError error = sender.load(text.data(), text.size(), target, mycall, line);
        const BatchSender::Progress after = sender.progress(0);
        // With an error the last batch stays.
        assert(error == PasteError::None ? after.state == BatchSender::State::Loaded
                                         : after.state == before.state && after.index == before.index && after.parts == before.parts);
        return error;
    };
    for (const Signed *batch : {&one, &three, &full, &last})
    {
        std::vector<std::string> back(batch->parts.rbegin(), batch->parts.rend());
        assert(load(join(batch->parts), "n0call-10") == PasteError::None && sender.progress(0).parts == batch->parts.size());
        assert(load("\r\n" + join(back, "\r\n\r\n") + join(back)) == PasteError::None);
        assert(!strcmp(sender.target(), "N0CALL-10"));
        // Without any single part.
        for (size_t i = 0; i < batch->parts.size(); ++i)
        {
            auto parts = batch->parts;
            parts.erase(parts.begin() + i);
            assert(load(join(parts)) == PasteError::MissingPart && !line);
        }
    }
    // Whole packets name the target and the sender.
    assert(load(lossyPackets, "") == PasteError::None && !strcmp(sender.target(), "N0CALL-10"));
    assert(load(lossyPackets, "N0CALL-11") == PasteError::WrongTarget && line == 1);
    assert(load(lossyPackets, "", "N0CALL-8") == PasteError::WrongSender && line == 1);
    const std::string all = join(one.parts);
    assert(load(all, "") == PasteError::WrongTarget && load(all, "N0CALL-7") == PasteError::WrongTarget);
    assert(load(all, "no call") == PasteError::WrongTarget && load(all, "N0CALL-10", "") == PasteError::WrongSender);
    // Spaces at the end get lost when somebody copies the text.
    std::string trimmed = join(three.parts);
    trimmed.erase(trimmed.find(" \n"), 1);
    assert(load(trimmed) == PasteError::None);

    assert(load("") == PasteError::NoParts && load(" \n\n") == PasteError::NoParts);
    assert(load(all + "Batch 000 from") == PasteError::NotAPart && line == one.parts.size() + 1);
    assert(load(std::string(300, 'x')) == PasteError::NotAPart && line == 1);
    assert(load(all + std::string(pasteLimit, '\n')) == PasteError::TooLong);
    assert(load(one.parts[0] + "\n" + three.parts[1]) == PasteError::TwoBatches && line == 2);
    auto parts = one.parts;
    parts.push_back(changed(parts[3]));
    assert(load(join(parts)) == PasteError::TwoVersions && line == parts.size());
    parts = one.parts;
    parts[7] = changed(parts[7]);
    assert(load(join(parts)) == PasteError::WrongChecksum && !line);
    assert(load(all) == PasteError::None && sender.start(defaultPace, 0));
    assert(sender.load(all.data(), all.size(), "", "N0CALL-7", line) == PasteError::Busy);
}

static void testSender()
{
    using State = BatchSender::State;
    BatchSender sender;
    assert(sender.confirm(trialConfirm, strlen(trialConfirm), 0) == PasteError::NoParts);
    unsigned line;
    char out[replyChars + 1];
    const std::string text = join(three.parts);
    assert(sender.load(text.data(), text.size(), "N0CALL-10", "N0CALL-7", line) == PasteError::None);
    uint32_t now = UINT32_MAX - 50000;
    std::vector<std::string> sent;
    const auto pass = [&](uint32_t seconds, bool idle = true) {
        for (sent.clear(); seconds; --seconds, now += 1000)
            if (sender.poll(now, idle, out))
                sent.push_back(out);
    };
    // One message for each pace, and only when the one before has left.
    assert(sender.start(1, now) && !sender.poll(now, false, out));
    pass(1);
    assert(sent.size() == 1);
    sender.cancel(now);
    pass(300);
    assert(sent.empty() && sender.progress(now).state == State::Cancelled && sender.start(defaultPace, now));
    pass(100, false);
    assert(sent.empty());
    pass(200);
    assert(sent == three.parts && sender.progress(now).state == State::Waiting && !sender.progress(now).left);
    // It repeats what the device asks for, and ignores letters that do not exist.
    assert(!sender.receive("N0CALL-11", "#001?A", now) && !sender.receive("N0CALL-10", "#002?A", now) && !sender.receive("N0CALL-10", "hello", now));
    assert(sender.receive("N0CALL-10", "#001?bzCQR~ d", now));
    pass(60);
    assert((sent == std::vector<std::string>{three.parts[1], three.parts[3], three.parts[6]}) && sender.progress(now).requests == 1);
    assert(sender.receive("N0CALL-10", "#001?QR", now));
    pass(10);
    assert(sent.empty());
    assert(sender.receive("n0call-10", "#001?*", now) && sender.progress(now).left == three.parts.size());
    pass(20);
    // An answer ends it, also in the middle.
    assert(sender.receive("N0CALL-10", "#001 3/3 OK^OK^1", now));
    pass(300);
    assert(sent.empty() && sender.progress(now).state == State::Answered && !strcmp(sender.progress(now).answer, "3/3 OK^OK^1"));
    const std::string secret(secretChars, 'V'), right = "#001!" + secret;
    const auto confirm = [&](const std::string &line) { return sender.confirm(line.data(), line.size(), now); };
    // The second answer of a trial comes after the first.
    const char *const trial = "#001 TRIAL, CONFIRM WITHIN 10 MIN";
    assert(sender.start(defaultPace, now) && sender.receive("N0CALL-10", trial, now));
    // The device has only announced the change. Repeats of a confirmation would
    // reach it after the change, before anybody knows that it still works.
    assert(confirm(right) == PasteError::TooEarly);
    assert(sender.progress(now).state == State::Answered && !strcmp(sender.progress(now).answer, trial + 5));
    assert(sender.progress(now).state == State::Answered && sender.receive("N0CALL-10", "#001 RADIO BUSY", now));
    assert(sender.progress(now).state == State::Refused);
    assert(sender.receive("N0CALL-10", "#001 1/1 OK", now) && sender.receive("N0CALL-10", trial, now));
    assert(!strcmp(sender.progress(now).answer, "1/1 OK")); // The first answer again does not hide the second.

    // The confirmation repeats until the device says CONFIRMED.
    assert(confirm("#002!" + secret) == PasteError::TwoBatches && confirm(right + "V") == PasteError::NotAPart);
    assert(confirm(three.parts[0]) == PasteError::NotAPart && confirm("") == PasteError::NotAPart);
    assert(confirm("N0CALL-7>APE32L::N0CALL-11:" + right) == PasteError::WrongTarget);
    assert(confirm("N0CALL-8>APE32L::N0CALL-10:" + right) == PasteError::WrongSender);
    assert(confirm("N0CALL-7>APE32L::N0CALL-10:" + right) == PasteError::None && confirm(right) == PasteError::Busy);
    sender.cancel(now);
    assert(confirm(" " + right + "\r\n") == PasteError::None);
    pass(61);
    assert((sent == std::vector<std::string>{right, right, right}));
    assert(sender.receive("N0CALL-10", "#001 1/1 OK", now) && sender.receive("N0CALL-10", "#001 NOT CONFIRMED", now));
    assert(sender.receive("N0CALL-10", "#001?*", now) && sender.progress(now).state == State::Confirming);
    assert(sender.receive("N0CALL-10", "#001 CONFIRMED", now) && sender.progress(now).state == State::Answered);
    assert(sender.receive("N0CALL-10", "#001 1/1 OK", now) && !strcmp(sender.progress(now).answer, "CONFIRMED"));
    pass(100);
    assert(sent.empty() && confirm(right) == PasteError::None);
    pass(600);
    assert(sent.size() == confirmLimit && sender.progress(now).state == State::NoAnswer);
    assert(sender.receive("N0CALL-10", trial, now) && confirm(right) == PasteError::None); // A late repeat of the first answer.
    sender.cancel(now);
    assert(!sender.progress(now).mayConfirm); // This batch is no trial, so a page does not offer it.
    // Without any answer it stops after a few rounds. With endless requests it stops too.
    const uint32_t start = now;
    assert(sender.start(defaultPace, now));
    pass(3600);
    assert(sent.size() == roundLimit * three.parts.size() && sender.progress(now).state == State::NoAnswer && now - start > sendLimit);
    assert(confirm(right) == PasteError::TooEarly); // Nor when nothing came at all.
    assert(sender.start(minPace, now));
    size_t count = 0;
    for (int i = 0; i < 3600; ++i, now += 1000)
    {
        sender.receive("N0CALL-10", "#001?*", now);
        count += sender.poll(now, true, out);
    }
    assert(count == sendFactor * three.parts.size() && sender.progress(now).state == State::NoAnswer);
}

// Milliseconds on the air for a message in a LoRa APRS frame: 125 kHz, 4/5,
// 8 symbols of preamble, 3 bytes in front of a header with one digipeater.
static uint32_t airtime(unsigned sf, size_t text)
{
    const int bits = 8 * (3 + strlen("N0CALL-7>APE32L,WIDE1-1::N0CALL-10:") + text), slow = sf > 10 ? 2 : 0;
    const int blocks = std::max(0, (bits - 4 * static_cast<int>(sf) + 28 + 16 + 4 * static_cast<int>(sf - slow) - 1) / (4 * static_cast<int>(sf - slow)));
    return static_cast<uint32_t>((8 + 4.25 + 8 + 5 * blocks) * (1 << sf) / 125 + 0.5);
}

// Both ends over one half duplex channel that loses messages, as somebody would
// do it who acts at once. whole: a trial and its confirmation, not only a batch.
static void channel(unsigned sf, uint32_t pace, unsigned loss, bool whole)
{
    using State = BatchSender::State;
    constexpr int trials = 400;
    std::mt19937 random(1);
    struct Packet { uint32_t at; bool toDevice; std::string text; };
    std::vector<unsigned> messages, seconds, used;
    unsigned returned = 0, onAir = 0;
    for (int trial = 0; trial < trials; ++trial)
    {
        Device device(lossKey);
        FakeBoard board;
        board.now = 0;
        BatchSender sender;
        unsigned line, sent = 0;
        const char *const batch = whole ? trialPackets : lossyPackets;
        assert(sender.load(batch, strlen(batch), "", "N0CALL-7", line) == PasteError::None);
        std::vector<Packet> queue, flying; // The device repeats a checked answer every 30 s, 3 times, until it gets an ACK.
        uint32_t now = 0, free = 0, changed = 0;
        size_t taken = 0;
        bool confirming = false, done = false;
        const auto transmit = [&](bool toDevice, const std::string &text) {
            // An ACK is only "ack12". The rest of its text here tells what it is for.
            free = now + airtime(sf, text.compare(0, 3, "ack") ? text.size() : 5);
            onAir += free - now;
            flying.push_back({free, toDevice, text});
        };
        sender.start(pace, now);
        for (; !done && now < 3600000 && board.order.find('R') == std::string::npos; now += 100)
        {
            for (size_t i = 0; i < flying.size();)
            {
                if (now < flying[i].at) { ++i; continue; }
                const Packet packet = flying[i];
                flying.erase(flying.begin() + i);
                if (random() % 100 < loss)
                    continue;
                if (!packet.toDevice)
                {
                    sender.receive("N0CALL-10", packet.text.c_str(), now);
                    if (packet.text.find('?') == std::string::npos)
                        queue.push_back({now, true, "ack" + packet.text});
                }
                else if (!packet.text.compare(0, 3, "ack"))
                    queue.erase(std::remove_if(queue.begin(), queue.end(), [&](const Packet &q) { return "ack" + q.text == packet.text; }), queue.end());
                else
                {
                    board.confirmation.follow(board.session->confirmable());
                    if (board.confirmation.receive("N0CALL-7", packet.text.c_str(), now) == Taken::Chat)
                        device.offer("N0CALL-7", packet.text);
                }
            }
            char out[replyChars + 1];
            if (sender.poll(now, now >= free, out))
            {
                transmit(true, out);
                ++sent;
            }
            const auto progress = sender.progress(now);
            assert(progress.mayConfirm == (whole && progress.state == State::Answered && !strncmp(progress.answer, "1/1", 3)));
            if (progress.mayConfirm && !confirming)
            {
                confirming = true;
                assert(sender.confirm(trialConfirmPacket, strlen(trialConfirmPacket), now) == PasteError::None);
            }
            else if (progress.state == State::NoAnswer || (progress.state == State::Answered && (!whole || !strcmp(progress.answer, "CONFIRMED"))))
                done = true;

            device.now = now;
            board.now = now;
            board.session->handle(board.confirmation.poll(), now);
            if (board.session->ready())
                board.session->handle(device.receiver->poll(now, device.clock), now);
            board.busy = now < free || std::any_of(queue.begin(), queue.end(), [&](const Packet &q) { return !q.toDevice && now >= q.at; });
            board.session->poll(now);
            if (now % 500 == 0)
                board.follow();
            changed = changed ? changed : board.order.find('a') != std::string::npos ? now : 0;
            for (; taken < board.sent.size(); ++taken)
                for (uint32_t copy = 0; copy < (board.sent[taken].find('?') == std::string::npos ? 4u : 1u); ++copy)
                    queue.push_back({now + copy * 30000, false, board.sent[taken]});
            for (size_t i = 0; i < queue.size(); ++i)
                if (now >= queue[i].at && now >= free)
                {
                    const Packet packet = queue[i];
                    queue.erase(queue.begin() + i);
                    transmit(packet.toDevice, packet.text);
                    break;
                }
        }
        returned += whole && board.flash["RF_FREQ"] != "433.775";
        if (sender.progress(now).state != State::Answered || (whole && !confirming) || !done)
            continue;
        messages.push_back(sent);
        seconds.push_back(now / 1000);
        used.push_back((now - changed) / 1000);
    }
    for (auto *list : {&messages, &seconds, &used})
        std::sort(list->begin(), list->end());
    const auto mean = [](const std::vector<unsigned> &v) { double sum = 0; for (unsigned x : v) sum += x; return sum / v.size(); };
    const auto high = [](const std::vector<unsigned> &v) { return v[v.size() * 95 / 100]; };
    printf("%s SF%-2u pace %4.1f s, loss %2u %%: %zu of %d done, %.1f messages (95 %%: %u), %.0f s (95 %%: %u)", whole ? "Trial" : "Batch", sf,
           pace / 1000.0, loss, messages.size(), trials, mean(messages), high(messages), mean(seconds), high(seconds));
    if (whole)
        printf(", confirmed %.0f s (95 %%: %u, most: %u) after the change, %u returned", mean(used), high(used), used.back(), returned);
    printf(", %.0f s on the air\n", onAir / 1000.0 / trials);
    assert(messages.size() >= trials * 97 / 100);
}

static void testLossyChannel()
{
    assert(airtime(12, 67) == 4104);
    for (const bool whole : {false, true})
        for (const unsigned loss : {0u, 10u, 20u})
            channel(12, defaultPace, loss, whole);
    // Without a digipeater nobody repeats the messages, so the pause can be shorter. Faster modes need less.
    channel(12, 6000, 0, true);
    channel(12, 6000, 20, true);
    channel(9, minPace, 0, true);
    channel(9, minPace, 20, true);
}

int main()
{
    testVectors();
    testKeys();
    testGoodBatches();
    testChangedFields();
    testReplay();
    testExpiry();
    testLoss();
    testOversizeAndChat();
    testFlood();
    testPlaces();
    testForgedParts();
    testRandomInput();
    testCommands();
    testSession();
    testAllowance();
    testPlainReceiver();
    testPlainSession();
    testFailedCommand();
    testOwner();
    testHangingTask();
    testForeignEdits();
    testConfirmation();
    testPaste();
    testSender();
    testLossyChannel();
    printf("Signed commands passed, %zu bytes for a receiver\n", sizeof(Receiver));
}
