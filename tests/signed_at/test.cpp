#include "batch_sender.h"
#include "signed_batch.h"
#include "signed_commands.h"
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
    const auto send = [](uint32_t clock) {
        Device device(smallKey);
        device.clock = clock;
        const Kind kind = device.send(one).kind;
        assert(device.flash.next == 1);
        // It is used up, also if the device forgets the time.
        device.clock = 0;
        assert(device.send(one).kind == Kind::None);
        return kind;
    };
    assert(send(end - 1) == Kind::Run && send(0) == Kind::Run);
    assert(send(end) == Kind::Expired && send(UINT32_MAX) == Kind::Expired);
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
    void run(const char *command, char *reply, size_t size) override
    {
        ran.push_back(command);
        const std::string text = command;
        snprintf(reply, size, "%s", text == "AT+SAVECONFIG" ? save : text == "AT+DIM=9" ? "ERR" : text == "AT+LONG?" ? std::string(200, 'L').c_str()
                                    : text == "AT+ODD?" ? "a{b|c~d\r\n" : text.back() == '?' ? "1" : "OK");
    }
};

static void testCommands()
{
    const auto check = [](const char *commands, const std::string &reply, size_t ran, bool restart = false, const char *save = "OK") {
        Fake fake;
        fake.save = save;
        const Outcome outcome = runCommands(10, commands, fake);
        if (reply != outcome.reply)
            printf("%s: %s\n", commands, outcome.reply);
        assert(outcome.complete == (!strstr(outcome.reply, "ERR") && !strstr(outcome.reply, "Failed")));
        assert(reply == outcome.reply && fake.ran.size() == ran && outcome.restart == restart);
    };
    check("AT+DIGI_EN=1", "#00A 1/1 OK", 1);
    check("AT+DIGI_EN=1^AT+DIGI_EN?^AT", "#00A 3/3 OK^1^OK", 3);
    check("AT+DIGI_EN=1^AT+DIM=9^AT+SAVECONFIG", "#00A 1/3 OK^ERR", 2);
    check("AT+LONG?^AT", "#00A 2/2 " + std::string(58, 'L'), 2);
    check("AT+ODD?", "#00A 1/1 a.b.c.d..", 1);
    check("AT+SAVECONFIG^AT+RESET", "#00A 2/2 OK^RESTART", 1, true);
    check("AT+RESTART", "#00A 1/1 RESTART", 0, true);
    // Nothing of a batch runs if one command is not allowed.
    for (const char *bad : {"AT+DIGI_EN=1^AT+HTTP_PASSWORD=\"x\"", "AT+RESET^AT", "AT^hello", "AT^", "AT^ATX", "^AT", "", "AT+RESET ^AT", "AT+RF_FREQ=433.775^AT+SAVECONFIG", "AT+RF_FREQ=433.775^AT+RESET", "AT^AT+CONFIRM=001", "AT+CONFIRM=001^AT", "AT+CONFIRM=1", "AT+NEW_SECRET=x"})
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
    assert(ruleOf("AT+DIGI_EN=1") == Rule::Run && ruleOf("AT+RF_FREQ=433.775") == Rule::Trial);
}

// A device with settings in RAM and flash.
struct FakeBoard final : Board
{
    using Settings = std::map<std::string, std::string>;
    Settings flash{{"RF_FREQ", "433.0"}, {"DIGI_EN", "0"}}, ram = flash, radio = flash;
    std::vector<std::string> sent;
    std::string order; // r reply, w write flash, a apply, R restart.
    bool busy = false, radioFree = true, radioWorks = true, flashWorks = true, held = false, changing = false;

    void run(const char *command, char *reply, size_t size) override
    {
        const std::string text = command;
        const size_t equals = text.find('=');
        if (text == "AT+SAVECONFIG")
            return (void)snprintf(reply, size, held || !saveSettings() ? "Failed to Save Configuration" : "Configuration Saved");
        const bool bad = text == "AT+RF_BW=9";
        if (equals != std::string::npos && !bad)
            ram[text.substr(3, equals - 3)] = text.substr(equals + 1);
        snprintf(reply, size, bad ? "ERR" : "OK");
    }
    void reply(const char *to, const char *text, bool repeat) override
    {
        assert(strlen(text) <= replyChars && std::string(to) == "N0CALL-7");
        assert(repeat == !(strchr(text, '?') || strstr(text, "WRONG")));
        sent.push_back(text);
        order += 'r';
        busy = true;
    }
    bool txIdle() override { return !busy; }
    bool saveSettings() override
    {
        assert(!held);
        if (flashWorks)
            flash = ram;
        order += 'w';
        return flashWorks;
    }
    void holdSaves(bool hold) override { held = hold; }
    bool beginChange() override { return !changing && (changing = radioFree); }
    bool endChange(bool apply) override
    {
        assert(changing);
        changing = false;
        if (apply)
            radio = ram;
        order += apply ? "a" : "";
        return radioWorks;
    }
    void restart() override
    {
        ram = radio = flash;
        held = changing = busy = false;
        order += 'R';
        session = std::make_unique<Session>(*this);
    }
    void batch(uint32_t index, const char *commands, Kind kind = Kind::Run)
    {
        Event event;
        event.kind = kind;
        event.index = index;
        strcpy(event.sender, "N0CALL-7");
        strcpy(event.text, commands);
        assert(session->ready());
        session->handle(event, now);
    }
    // The transmitter sends what waits after 5 seconds.
    void pass(uint32_t seconds, bool transmit = true)
    {
        for (uint32_t i = 1; i <= seconds; ++i)
        {
            busy = busy && !(transmit && i >= 5);
            session->poll(now += 1000);
        }
    }
    std::unique_ptr<Session> session = std::make_unique<Session>(*this);
    uint32_t now = UINT32_MAX - 300000;
};

static void testSession()
{
    const FakeBoard::Settings old = FakeBoard().flash;
    FakeBoard::Settings changed = old;
    changed["RF_FREQ"] = "433.775";
    const char *const trial = "AT+RF_FREQ=433.775";
    {
        // Simple answers and a normal batch.
        FakeBoard board;
        board.batch(1, "zBR", Kind::Ask);
        board.batch(1, "", Kind::WrongSignature);
        board.batch(1, "", Kind::NotStored);
        board.batch(1, "", Kind::Expired);
        board.batch(2, "AT+DIGI_EN=1^AT+SAVECONFIG");
        board.batch(3, "AT+HTTP_PASSWORD=x");
        board.batch(4, "AT+CONFIRM=003");
        assert((board.sent == std::vector<std::string>{"#001?zBR", "#001 WRONG SIGNATURE", "#001 NOT STORED", "#001 EXPIRED",
                                                       "#002 2/2 OK^Configuration Saved", "#003 0/1 NOT ALLOWED", "#004 NO SUCH TRIAL"}));
        assert(board.flash["DIGI_EN"] == "1" && board.session->ready());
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
        // Confirmed. The answers go out before and after the change. Flash changes last.
        FakeBoard board;
        board.ram["DIGI_EN"] = "1"; // Not saved by the user, but in use: this is an old value too.
        board.batch(5, trial);
        assert(board.sent.back() == "#005 TRIAL, NEEDS AT+CONFIRM=005 IN 10 MIN");
        assert(board.radio == old && board.flash["DIGI_EN"] == "1" && board.held);
        board.pass(4);
        assert(board.ram["RF_FREQ"] == "433.0"); // Not before the answer has left.
        board.pass(8);
        assert(board.radio["RF_FREQ"] == "433.775" && board.flash["RF_FREQ"] == "433.0" && board.order == "wrar");
        assert(board.sent.back() == "#005 1/1 OK" && board.session->status(board.now).phase == Phase::OnTrial);
        board.batch(6, "AT+SAVECONFIG");
        assert(board.sent.back() == "#006 0/1 Failed to Save Configuration" && board.flash["RF_FREQ"] == "433.0");
        board.batch(7, trial);
        assert(board.sent.back() == "#007 ANOTHER TRIAL IS RUNNING");
        board.batch(8, "AT+CONFIRM=007");
        assert(board.sent.back() == "#008 NO SUCH TRIAL");
        board.pass(300);
        const uint32_t left = board.session->status(board.now).secondsLeft;
        assert(left > 290 && left < 300);
        board.flashWorks = false;
        board.batch(9, "AT+CONFIRM=005");
        assert(board.sent.back() == "#009 NOT SAVED" && board.held && board.session->status(board.now).secondsLeft == left);
        board.flashWorks = true;
        board.batch(10, "AT+CONFIRM=005");
        assert(board.sent.back() == "#00A CONFIRMED" && !board.held && board.flash["RF_FREQ"] == "433.775");
        board.pass(1000);
        assert(board.order.find('R') == std::string::npos && board.session->status(board.now).phase == Phase::Idle);
        board.batch(11, "AT+CONFIRM=005");
        assert(board.sent.back() == "#00B NO SUCH TRIAL");
    }
    // Without a confirmation the old values return after 10 minutes, and after a power cut at any time.
    for (uint32_t cut = 0; cut <= 700; ++cut)
    {
        FakeBoard board;
        board.batch(5, trial);
        board.pass(cut);
        const bool returned = board.order.back() == 'R';
        assert(board.flash == old && returned == (cut >= 608) && (returned || cut < 7 || board.radio == changed));
        board.restart();
        assert(board.radio == old && board.ram == old && !board.held);
    }
    {
        // It does not start if the old values are not safe.
        FakeBoard board;
        board.flashWorks = false;
        board.batch(5, trial);
        board.pass(100);
        assert(board.sent.back() == "#005 OLD SETTINGS NOT SAVED" && board.radio == old && !board.held && board.session->ready());
    }
    for (const bool works : {false, true})
    {
        // A command that fails, or a radio that refuses the settings: straight back.
        FakeBoard board;
        board.radioWorks = works;
        board.batch(5, works ? "AT+RF_FREQ=433.775^AT+RF_BW=9^AT" : trial);
        board.pass(8);
        assert(board.sent.back() == (works ? "#005 1/3 OK^ERR" : "#005 RADIO REFUSED THE SETTINGS"));
        assert(!board.session->ready() && board.order.back() == 'r');
        board.pass(10);
        assert(board.order.back() == 'R' && board.radio == old && board.ram == old);
    }
    {
        // The radio stays busy: a retry, and then nothing changes.
        FakeBoard board;
        board.radioFree = false;
        board.batch(5, trial);
        board.pass(60);
        assert(board.session->status(board.now).phase == Phase::Announced && board.ram == old);
        board.pass(60);
        assert(board.sent.back() == "#005 RADIO BUSY" && board.session->ready() && !board.held && board.ram == old);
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
        const PasteError error = sender.load(text.data(), text.size(), target, mycall, line);
        assert((sender.progress(0).state == BatchSender::State::Loaded) == (error == PasteError::None));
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
    assert(!sender.start(defaultPace, 0) && load(all) == PasteError::None && sender.start(defaultPace, 0));
    assert(sender.load(all.data(), all.size(), "", "N0CALL-7", line) == PasteError::Busy);
}

static void testSender()
{
    using State = BatchSender::State;
    BatchSender sender;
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
    // The second answer of a trial comes after the first.
    assert(sender.start(defaultPace, now) && sender.receive("N0CALL-10", "#001 TRIAL, NEEDS AT+CONFIRM=001 IN 10 MIN", now));
    assert(sender.progress(now).state == State::Answered && sender.receive("N0CALL-10", "#001 RADIO BUSY", now));
    assert(sender.progress(now).state == State::Refused);
    // Without any answer it stops after a few rounds. With endless requests it stops too.
    const uint32_t start = now;
    assert(sender.start(defaultPace, now));
    pass(3600);
    assert(sent.size() == roundLimit * three.parts.size() && sender.progress(now).state == State::NoAnswer && now - start > sendLimit);
    assert(sender.start(minPace, now));
    size_t count = 0;
    for (int i = 0; i < 3600; ++i, now += 1000)
    {
        sender.receive("N0CALL-10", "#001?*", now);
        count += sender.poll(now, true, out);
    }
    assert(count == sendFactor * three.parts.size() && sender.progress(now).state == State::NoAnswer);
}

// Both ends over one half duplex channel that loses messages. Prints the cost of a batch.
static void testLossyChannel()
{
    constexpr uint32_t air = 4100; // A message at SF12, 125 kHz.
    std::mt19937 random(1);
    struct Packet { uint32_t start; bool toDevice, repeat; std::string text; };
    for (const unsigned loss : {0u, 10u, 20u})
    {
        constexpr int trials = 400;
        std::vector<unsigned> messages, seconds, answers;
        int completed = 0;
        for (int trial = 0; trial < trials; ++trial)
        {
            Device device(lossKey);
            FakeBoard board;
            BatchSender sender;
            unsigned line;
            assert(sender.load(lossyPackets, strlen(lossyPackets), "", "N0CALL-7", line) == PasteError::None);
            std::vector<Packet> queue; // Waiting on the device side. The result repeats every 30 s, 3 times, without an ACK.
            uint32_t now = 0, free = 0;
            size_t taken = 0;
            unsigned replies = 0;
            const auto lost = [&] { return random() % 100 < loss; };
            std::vector<Packet> flying;
            sender.start(defaultPace, now);
            while (sender.progress(now).seconds < 3600 && (sender.progress(now).state == BatchSender::State::Sending || sender.progress(now).state == BatchSender::State::Waiting))
            {
                for (size_t i = 0; i < flying.size();)
                {
                    if (now < flying[i].start + air) { ++i; continue; }
                    const Packet packet = flying[i];
                    flying.erase(flying.begin() + i);
                    if (lost())
                        continue;
                    if (packet.toDevice)
                        device.offer("N0CALL-7", packet.text);
                    else
                        sender.receive("N0CALL-10", packet.text.c_str(), now);
                }
                char out[replyChars + 1];
                if (sender.poll(now, now >= free, out))
                {
                    flying.push_back({now, true, false, out});
                    free = now + air;
                }
                device.now = now;
                board.session->handle(device.receiver->poll(now, device.clock), now);
                board.session->poll(now);
                board.busy = false;
                for (; taken < board.sent.size(); ++taken)
                {
                    const bool repeat = board.sent[taken].find('?') == std::string::npos;
                    for (uint32_t copy = 0; copy < (repeat ? 4u : 1u); ++copy)
                        queue.push_back({now + copy * 30000, false, repeat, board.sent[taken]});
                }
                for (size_t i = 0; i < queue.size(); ++i)
                    if (now >= queue[i].start && now >= free)
                    {
                        queue[i].start = now;
                        flying.push_back(queue[i]);
                        queue.erase(queue.begin() + i);
                        free = now + air;
                        ++replies;
                        break;
                    }
                now += 100;
            }
            const auto progress = sender.progress(now);
            if (progress.state != BatchSender::State::Answered)
                continue;
            ++completed;
            messages.push_back(progress.sent);
            answers.push_back(replies);
            seconds.push_back(progress.seconds);
        }
        const auto mean = [](const std::vector<unsigned> &v) { double sum = 0; for (unsigned x : v) sum += x; return sum / v.size(); };
        std::sort(seconds.begin(), seconds.end());
        std::sort(messages.begin(), messages.end());
        printf("Loss %2u %%: %d of %d answered, %.1f messages (95 %%: %u) and %.1f answers, %.0f s (95 %%: %u s)\n", loss, completed, trials,
               mean(messages), messages[messages.size() * 95 / 100], mean(answers), mean(seconds), seconds[seconds.size() * 95 / 100]);
        assert(completed >= trials * 98 / 100 && (loss || messages.back() == lossy.parts.size()));
    }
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
    testPaste();
    testSender();
    testLossyChannel();
    printf("Signed commands passed, %zu bytes for a receiver\n", sizeof(Receiver));
}
