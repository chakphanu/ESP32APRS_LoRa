#include "signed_batch.h"
#include "signed_commands.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace fw;
using namespace fw::signed_at;
using Kind = Event::Kind;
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
    bool offer(const std::string &sender, const std::string &text) { return receiver->receive(call.c_str(), sender.c_str(), text.c_str(), now); }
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
    // Uploading a key again never brings used signatures back.
    Key later, big;
    assert(readKey(smallKeyLater, later) && later.next == 5 && readKey(bigKey, big));
    assert(replaceKey(later, key).next == 5 && replaceKey(key, later).next == 5);
    assert(replaceKey(later, big).next == 0 && !memcmp(replaceKey(later, big).lms, big.lms, sizeof(big.lms)));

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
        assert(batch->parts.size() == (batch->commands.size() + expiryChars + 61) / 62 + (line == bigKey ? 18 : 16));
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
            ++refused;
        }
    assert(refused > 1000);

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
    ask = device.wait(lifeLimit);
    assert(ask.kind == Kind::Ask && device.wait(lifeLimit).kind == Kind::None);

    // With less than half of the parts it stays silent, and forgets the batch.
    Device quiet(smallKey);
    assert(quiet.send(one.sender, {one.parts.begin(), one.parts.begin() + 8}).kind == Kind::None);
    assert(quiet.wait(lifeLimit).kind == Kind::None);
    assert(quiet.send(one.sender, {one.parts.begin() + 8, one.parts.end()}).kind == Kind::None);
}

static void testOversizeAndChat()
{
    Device device(bigKey);
    for (const char *chat : {"", "#", "#0", "#00", "#000", "#000A", "#000a", "#0000", "#000S!!", "#000d!!", "#0004AT", "#000Ahello", "#0000AT", "#0000F89AT", "#0000F8W3AT",
                             "#0000hello", "#00W0F893AT", "#00a0F893AT", "hello", "AT+RESET", "#000aF893AT{1", "#000aF893AT~", "#V000F893AT", "#HELLO world"})
        assert(!device.offer("N0CALL", chat));
    const std::string head = "#000";
    assert(!device.offer("N0CALL", head + "0F893AT" + std::string(57, 'x')));
    assert(!device.offer("N0CALL", head + "0F893AT" + std::string(100000, 'x')));
    assert(!device.offer("N0CALL", head + "A" + std::string(61, '!')) && !device.offer("N0CALL", head + "A" + std::string(63, '!')));
    assert(!device.offer("N0CALL", head + "R" + std::string(62, '!')) && device.offer("N0CALL", head + "R" + std::string(56, '!')));
    assert(!device.offer("N0CALLN0CALL", head + "0F893AT") && !device.offer("", head + "0F893AT"));
    assert(device.offer("N0CALL", head + "0F893AT" + std::string(56, 'x')));
    // A height 5 key has 16 signature parts.
    Device small(smallKey);
    assert(!small.offer("N0CALL", head + "Q" + std::string(62, '!')) && !small.offer("N0CALL", head + "R" + std::string(56, '!')));
    // Characters that stand for more than 32 bits.
    auto parts = one.parts;
    parts[1].replace(5, 62, 62, 'u');
    assert(small.send(one.sender, parts).kind == Kind::WrongSignature);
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

static void testFlood()
{
    // Strangers send parts of batches without end, many between two real ones.
    Device device(smallKey);
    unsigned asks = 0;
    hashes = 0;
    Event result;
    unsigned stranger = 0;
    const uint32_t start = device.now;
    for (const auto &part : one.parts)
    {
        assert(device.offer(one.sender, part));
        for (int i = 0; i < 1000; ++i, ++stranger)
        {
            auto fake = "#00" + std::string(1, "0123456789ABCDEFGHIJKLMNOPQRSTUV"[stranger % 32]) + one.parts[1 + stranger % 16].substr(4);
            fake[10] = 'x';
            device.offer("X" + std::to_string(stranger % 7) + "YZ", fake);
            const Event event = device.receiver->poll(device.now += 10, device.clock);
            asks += event.kind == Kind::Ask || event.kind == Kind::WrongSignature;
            if (event.kind == Kind::Run)
                result = event;
        }
    }
    assert(result.kind == Kind::Run && one.commands == result.text);
    // Signature checks are limited by time, not by the number of messages.
    const unsigned limit = 1 + 2 * ((device.now - start) / verifyGap + 1);
    printf("Flood: %u foreign messages, %lu hashes, %u answers\n", stranger, hashes, asks);
    assert(hashes < limit * 26ul * 255 && asks < stranger / 9);

    // Complete wrong batches as fast as possible.
    Device busy(smallKey);
    hashes = 0;
    for (int i = 0; i < 1000; ++i)
        for (const auto &part : one.parts)
        {
            busy.offer("X1YZ", part);
            busy.receiver->poll(busy.now += 1, busy.clock);
        }
    assert(hashes < 4ul * 26 * 255);
    printf("17000 messages in 17 s: %lu hashes\n", hashes);
    assert(!busy.flash.saves);

    // A stranger who stays quiet loses the place to another sender.
    Device shared(smallKey);
    assert(shared.offer("X1YZ", "#0080F893AT"));
    shared.now += askAfter;
    assert(shared.send(other).kind == Kind::Run);
    // Once started, no other stranger can take the place, nor can an older batch of its sender.
    Device kept(smallKey);
    Event event;
    for (const auto &part : other.parts)
    {
        kept.offer(other.sender, part);
        kept.offer(other.sender, "#0010F893AT");
        kept.offer("X1YZ", "#0080F893AT");
        event = kept.receiver->poll(kept.now += 10000, kept.clock);
    }
    assert(event.kind == Kind::Run && other.commands == event.text);
    // A newer batch of the same sender replaces the one it gave up.
    Device again(smallKey);
    again.send(one.sender, {one.parts.begin(), one.parts.begin() + 12});
    assert(again.send(three).kind == Kind::Run);
}

static void testForgedParts()
{
    // Somebody uses the callsign of the sender and is first with a wrong part.
    for (const size_t bad : {size_t{0}, size_t{4}, three.parts.size() - 2})
    {
        Device device(smallKey);
        std::string fake = three.parts[bad];
        fake[20] ^= 1;
        std::vector<std::string> parts = three.parts;
        parts.insert(parts.begin(), fake);
        assert(device.send(three.sender, parts).kind == Kind::None);
        const Event ask = device.wait(lifeLimit);
        assert(ask.kind == Kind::Ask && !device.flash.saves);
        // It wants the disputed parts again. One changed command part puts all of them in doubt.
        assert(ask.text == (bad ? three.parts[bad].substr(4, 1) : "z"));
        const Event event = device.send(three.sender, {bad ? three.parts.begin() + bad : three.parts.begin(),
                                                       bad ? three.parts.begin() + bad + 1 : three.parts.begin() + 4});
        assert(event.kind == Kind::Run && three.commands == event.text);
    }
    {
        // If the batch is complete before the right version arrives, all parts are needed again.
        Device device(smallKey);
        std::string fake = one.parts.back();
        fake[20] ^= 1;
        device.offer(one.sender, fake);
        assert(device.send(one).kind == Kind::WrongSignature && !device.flash.saves);
        device.now += verifyGap;
        assert(device.send(one).kind == Kind::Run);
    }
    // With a forged copy ahead of every part, nothing wrong runs, and checks stay rare.
    Device device(smallKey);
    hashes = 0;
    const uint32_t start = device.now;
    for (int i = 0; i < 100; ++i)
        for (const auto &part : one.parts)
        {
            std::string fake = part;
            fake[6] ^= 1;
            for (const auto &text : {fake, part})
            {
                device.offer(one.sender, text);
                assert(device.receiver->poll(device.now += 500, device.clock).kind != Kind::Run);
            }
        }
    assert(hashes && hashes < ((device.now - start) / verifyGap + 1) * 26ul * 255);
    // Once that stops, a complete batch gets through.
    device.now += silenceLimit;
    device.receiver->poll(device.now, device.clock);
    assert(device.send(one).kind == Kind::Run);

    // The last command part under a lower number, which hides a command.
    Device cut(smallKey);
    std::string early = three.parts[3];
    early[4] = '1';
    std::vector<std::string> parts = three.parts;
    parts.insert(parts.begin(), early);
    assert(cut.send(three.sender, parts).kind == Kind::None && !cut.flash.saves);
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
        text += random(2) ? std::string(random(4) ? 62 : 56, '!' + random(85)) : "F893AT" + std::string(random(59), ' ' + random(95));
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
    for (const char *bad : {"AT+DIGI_EN=1^AT+HTTP_PASSWORD=\"x\"", "AT+RESET^AT", "AT^hello", "AT^", "AT^ATX", "^AT", "", "AT+RESET ^AT", "AT^AT+RF_FREQ=433.775", "AT+NEW_SECRET=x"})
    {
        Fake fake;
        const Outcome outcome = runCommands(1, bad, fake);
        assert(fake.ran.empty() && !outcome.restart && strstr(outcome.reply, " NOT ALLOWED"));
    }
    const std::string many = [] { std::string text = "AT"; while (text.size() + 3 <= commandChars) text += "^AT"; return text; }();
    check(many.c_str(), "#00A 81/81 OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK^OK", 81);
    check("AT+SAVECONFIG^AT+RESET", "#00A 0/2 Failed to Save Configuration", 1, false, "Failed to Save Configuration");

    for (const auto &[command, rule] : scriptRules)
        assert(ruleOf(command) == rule);
    for (const char *bad : {"", "at", "AT ", "ATX", "AT+", "AT+?", "AT+=1", "AT+NEW_SECRET=x", "AT+RESET ", "AT+SAVECONFIG=1", "AT+DIGI_=1",
                            "AT+digi_en=1", "AT+DIGI_EN", "AT+DIGI_EN =1", "AT+EN=1", "AT+DIGI_EN AUTO=1", "AT+DIGI_EN? ", "AT+WIFI_SCAN"})
        assert(ruleOf(bad) == Rule::Refused);
    assert(ruleOf("AT+DIGI_EN=1") == Rule::Run && ruleOf("AT+RF_FREQ=433.775") == Rule::Trial);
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
    testForgedParts();
    testRandomInput();
    testCommands();
    printf("Signed commands passed, %zu bytes for a receiver\n", sizeof(Receiver));
}
