#include "signed_batch.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace fw::signed_at {
namespace {
constexpr char label[] = "ESP32APRS signed AT 3";
constexpr char keyStart[] = "SAT1:";
constexpr uint32_t bit(unsigned n) { return uint32_t{1} << n; }

int hexValue(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

int digitValue(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'V' ? c - 'A' + 10 : -1;
}

// Base 32, most significant digit first.
bool readNumber(const char *text, int digits, uint32_t &out)
{
    out = 0;
    for (; digits; --digits, ++text)
    {
        const int digit = digitValue(*text);
        if (digit < 0)
            return false;
        out = out * 32 + digit;
    }
    return true;
}

// Ascii85 without the short form for zeros. size is a multiple of 5.
bool decode(const char *text, size_t size, uint8_t *out)
{
    for (size_t i = 0; i < size; i += 5)
    {
        uint64_t value = 0;
        for (size_t j = 0; j < 5; ++j)
            value = value * 85 + static_cast<uint8_t>(text[i + j] - '!');
        if (value > UINT32_MAX)
            return false;
        for (int shift = 24; shift >= 0; shift -= 8)
            *out++ = static_cast<uint8_t>(value >> shift);
    }
    return true;
}

// A station and its other SSIDs share a callsign.
bool sameStation(const char *a, const char *b)
{
    const size_t size = strcspn(a, "-");
    return size == strcspn(b, "-") && !memcmp(a, b, size);
}

struct Part
{
    uint32_t index;
    bool signature, last;
    unsigned number;
    const char *text;
    size_t size;
};

bool readPart(const char *text, Part &out)
{
    if (text[0] != '#' || !readNumber(text + 1, 3, out.index))
        return false;
    const char kind = text[4];
    out.signature = kind >= 'A' && kind < static_cast<char>('A' + signatureParts);
    out.last = kind >= '0' && kind < static_cast<char>('0' + commandParts);
    if (!out.signature && !out.last && !(kind >= 'a' && kind < static_cast<char>('a' + commandParts - 1)))
        return false;
    out.number = kind - (out.signature ? 'A' : out.last ? '0' : 'a');
    out.text = text + 5;
    out.size = strnlen(out.text, partChars + 1);
    if (!out.size || out.size > partChars)
        return false;
    for (size_t i = 0; i < out.size; ++i)
    {
        const char c = out.text[i];
        if (out.signature ? c < '!' || c > 'u' : c < ' ' || c > '}' || c == '{' || c == '|')
            return false;
    }
    if (out.signature || out.number)
        return true;
    // Commands start with "AT", which keeps chat such as "#1000 is mine" out.
    uint32_t expiry;
    return readNumber(out.text, expiryChars, expiry) && !strncmp(out.text + expiryChars, "AT", 2);
}
} // namespace

bool readCall(const char *text, char out[callSize])
{
    text += strspn(text, " ");
    size_t size = strcspn(text, " ");
    if (text[size + strspn(text + size, " ")])
        return false;
    if (size > 2 && !memcmp(text + size - 2, "-0", 2))
        size -= 2;
    if (!size || size >= callSize || *text == '-')
        return false;
    for (size_t i = 0; i < size; ++i)
    {
        const char c = text[i] >= 'a' && text[i] <= 'z' ? text[i] - 'a' + 'A' : text[i];
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != '-')
            return false;
        out[i] = c;
    }
    out[size] = 0;
    return true;
}

void writeDeviceId(uint64_t mac, char out[deviceIdSize])
{
    for (int shift = 44; shift >= 0; shift -= 4)
        *out++ = "0123456789ABCDEF"[mac >> shift & 15];
    *out = 0;
}

void writeIndex(uint32_t index, char out[4])
{
    static constexpr char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV";
    for (int i = 2; i >= 0; --i, index >>= 5)
        out[i] = digits[index & 31];
    out[3] = 0;
}

bool readKey(const char *line, Key &out)
{
    // SAT1:<public key in hex>:<next index>:<first 8 hex digits of SHA-256 of the text before>
    constexpr size_t start = sizeof(keyStart) - 1, number = start + 2 * lms::publicKeySize + 1;
    if (strncmp(line, keyStart, start))
        return false;
    Key key;
    for (size_t i = 0; i < lms::publicKeySize; ++i)
    {
        const int high = hexValue(line[start + 2 * i]);
        const int low = high < 0 ? -1 : hexValue(line[start + 2 * i + 1]);
        if (low < 0)
            return false;
        key.lms[i] = static_cast<uint8_t>(high << 4 | low);
    }
    const unsigned height = lms::height(key.lms);
    if (!height || line[number - 1] != ':')
        return false;
    const size_t digits = strspn(line + number, "0123456789");
    if (!digits || digits > 5 || line[number + digits] != ':')
        return false;
    key.next = strtoul(line + number, nullptr, 10);
    if (key.next > bit(height))
        return false;
    uint8_t check[32];
    lms::sha256({{line, number + digits}, {nullptr, 0}, {nullptr, 0}}, check);
    const char *const end = line + number + digits + 1;
    for (int i = 0; i < 8; ++i)
        if (hexValue(end[i]) != (check[i / 2] >> (i % 2 ? 0 : 4) & 15))
            return false;
    if (end[8 + strspn(end + 8, " \r\n")])
        return false;
    out = key;
    return true;
}

Key replaceKey(const Key &current, const Key &uploaded)
{
    Key result = uploaded;
    if (!memcmp(current.lms, uploaded.lms, sizeof(current.lms)) && current.next > uploaded.next)
        result.next = current.next;
    return result;
}

bool Receiver::Batch::complete(uint32_t signatureAll) const
{
    return signatureMask == signatureAll && commandCount && commandMask == bit(commandCount) - 1;
}

void Receiver::Batch::missing(uint32_t signatureAll, char *out) const
{
    // "z" is the last command part, whichever number it has.
    for (unsigned i = 0; i < commandParts; ++i)
        if (!(commandMask & bit(i)) && (commandCount ? i + 1 < commandCount : commandMask >> i))
            *out++ = static_cast<char>('a' + i);
    if (!commandCount || !(commandMask & bit(commandCount - 1)))
        *out++ = 'z';
    for (unsigned i = 0; i < signatureParts; ++i)
        if (signatureAll & ~signatureMask & bit(i))
            *out++ = static_cast<char>('A' + i);
    *out = 0;
}

Receiver::Receiver(const Key &trusted, const char *deviceId, IndexStore &indexStore)
    : key(trusted), store(indexStore), height(lms::height(trusted.lms)),
      signatureLength(height ? lms::signatureSize(height) / 4 * 5 : 0),
      signatureAll(bit((signatureLength + partChars - 1) / partChars) - 1)
{
    snprintf(device, sizeof(device), "%s", deviceId);
    if (strlen(device) != deviceIdSize - 1)
        height = 0; // Accept nothing without an identity to check against.
}

Receiver::Batch *Receiver::batchFor(bool own, const char *sender, uint32_t index, uint32_t now)
{
    Batch &batch = batches[own ? 0 : 1];
    const bool sameSender = batch.used && !strcmp(batch.sender, sender);
    if (sameSender && batch.index == index)
        return &batch;
    if (batch.used)
    {
        // A newer batch of the same sender replaces the old one. Another
        // sender has to wait until the current batch looks abandoned.
        const uint32_t patience = mostlyHere(batch) ? silenceLimit : askAfter;
        if (sameSender ? index < batch.index : now - batch.heard < patience)
            return nullptr;
    }
    batch = {};
    batch.used = true;
    strcpy(batch.sender, sender);
    batch.index = index;
    batch.started = batch.heard = now;
    return &batch;
}

bool Receiver::mostlyHere(const Batch &batch) const
{
    return 2 * __builtin_popcount(batch.signatureMask) >= __builtin_popcount(signatureAll);
}

bool Receiver::receive(const char *station, const char *from, const char *text, uint32_t now)
{
    Part part;
    char sender[callSize], mycall[callSize];
    if (!height || !readCall(station, mycall) || !readPart(text, part) || part.index < key.next || part.index >> height || !readCall(from, sender))
        return false;
    if (part.signature)
    {
        const size_t start = part.number * partChars;
        if (start >= signatureLength)
            return false;
        const size_t rest = signatureLength - start;
        if (part.size != (rest < partChars ? rest : partChars))
            return false;
    }

    Batch *const batch = batchFor(sameStation(sender, mycall), sender, part.index, now);
    if (!batch)
        return true;
    const uint32_t mine = bit(part.number);
    if (part.signature)
    {
        char *const place = batch->signature + part.number * partChars;
        if (batch->signatureMask & mine)
        {
            if (memcmp(place, part.text, part.size))
                batch->signatureDoubt |= mine;
            return true;
        }
        memcpy(place, part.text, part.size);
        batch->signatureMask |= mine;
    }
    else
    {
        char *const place = batch->commands + part.number * partChars;
        const uint8_t count = part.last ? part.number + 1 : 0;
        const bool fits = part.last ? !batch->commandCount && !(batch->commandMask >> part.number)
                                    : !batch->commandCount || part.number + 1 < batch->commandCount;
        if (batch->commandMask & mine || !fits)
        {
            const bool same = batch->commandMask & mine && batch->length[part.number] == part.size &&
                              !memcmp(place, part.text, part.size) &&
                              part.last == (batch->commandCount == part.number + 1);
            if (!same)
                batch->commandDoubt = bit(commandParts) - 1;
            return true;
        }
        // Spaces at the end of a message get lost on the way. Only the last
        // part may be short, so any other one is filled up again.
        memset(place, ' ', partChars);
        memcpy(place, part.text, part.size);
        batch->length[part.number] = static_cast<uint8_t>(part.size);
        batch->commandMask |= mine;
        if (count)
            batch->commandCount = count;
    }
    batch->heard = now;
    return true;
}

bool Receiver::verify(const Batch &batch, char *commands, uint32_t &expiry)
{
    if (!readNumber(batch.commands, expiryChars, expiry))
        return false;
    const size_t size = (batch.commandCount - 1) * partChars + batch.length[batch.commandCount - 1] - expiryChars;
    memcpy(commands, batch.commands + expiryChars, size);
    // What was signed: label, device, sender, index, expiry and commands, one per line.
    char message[sizeof(label) + deviceIdSize + callSize + 20 + commandChars];
    const size_t head = snprintf(message, sizeof(message), "%s\n%s\n%s\n%u\n%u\n", label, device, batch.sender,
                                 static_cast<unsigned>(batch.index), static_cast<unsigned>(expiry));
    memcpy(message + head, commands, size);
    commands[size] = 0;
    return decode(batch.signature, signatureLength, scratch) &&
           lms::verify(key.lms, batch.index, scratch, message, head + size);
}

Event Receiver::poll(uint32_t now, uint32_t unixTime)
{
    Event event;
    for (unsigned i = 0; i < 2; ++i)
    {
        Batch &batch = batches[i];
        if (verifyWait[i] && static_cast<int32_t>(now - verifyAfter[i]) >= 0)
            verifyWait[i] = false;
        if (!batch.used)
            continue;
        event.index = batch.index;
        strcpy(event.sender, batch.sender);

        if (batch.complete(signatureAll))
        {
            if (verifyWait[i])
                continue;
            uint32_t expiry;
            if (verify(batch, event.text, expiry))
            {
                // Store first. After a power cut the batch may be lost, but it
                // can never run twice.
                const uint32_t next = batch.index + 1;
                if (!store.save(next))
                {
                    batch.used = false;
                    event.kind = Event::Kind::NotStored;
                    return event;
                }
                key.next = next;
                for (Batch &other : batches)
                    if (other.index < next)
                        other.used = false;
                // An expired batch is used up as well. The clock could be lost later.
                event.kind = unixTime / 3600 >= expiry ? Event::Kind::Expired : Event::Kind::Run;
                return event;
            }
            event.text[0] = 0;
            verifyWait[i] = true;
            verifyAfter[i] = now + verifyGap;
            if ((batch.signatureDoubt || batch.commandDoubt) && ++batch.failed < verifyLimit)
            {
                // Somebody sent a different version of these parts. Get them again.
                batch.signatureMask &= ~batch.signatureDoubt;
                batch.commandMask &= ~batch.commandDoubt;
                if (batch.commandDoubt)
                    batch.commandCount = 0;
                batch.signatureDoubt = batch.commandDoubt = 0;
                batch.heard = now;
                return Event{};
            }
            batch.used = false;
            event.kind = Event::Kind::WrongSignature;
            return event;
        }

        const uint32_t silence = now - batch.heard;
        if (silence >= silenceLimit || now - batch.started >= lifeLimit)
            batch.used = false;
        else if (batch.asked < askLimit && silence >= askAfter << batch.asked && mostlyHere(batch))
        {
            // With half of the parts here, a stranger cannot make this device
            // send more than it was sent.
            ++batch.asked;
            batch.missing(signatureAll, event.text);
            event.kind = Event::Kind::Ask;
            return event;
        }
    }
    return Event{};
}
} // namespace fw::signed_at
