#include "signed_batch.h"

#include <algorithm>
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

// Ascii85 without the short form for zeros. size is a multiple of 5. The
// result is shorter and replaces the text.
bool decode(char *text, size_t size)
{
    uint8_t *out = reinterpret_cast<uint8_t *>(text);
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
    for (int i = 2; i >= 0; --i, index >>= 5)
        out[i] = base32Digits[index & 31];
    out[3] = 0;
}

bool readIndex(const char *text, uint32_t &out)
{
    return readNumber(text, 3, out);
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

bool KeyBook::valid() const
{
    Key key;
    return version == currentVersion && count <= capacity && (!inUse() || current(key));
}

bool KeyBook::inUse() const
{
    return std::any_of(lms, lms + sizeof(lms), [](uint8_t byte) { return byte; });
}

void KeyBook::retire()
{
    memset(lms, 0, sizeof(lms));
}

KeyBook::Entry *KeyBook::entryOf(const uint8_t *key)
{
    Entry *entry = entries;
    while (entry != entries + count && memcmp(entry->id, key + lms::keyIdAt, sizeof(entry->id)))
        ++entry;
    return entry;
}

bool KeyBook::install(const Key &uploaded)
{
    Entry *const entry = entryOf(uploaded.lms);
    if (entry == entries + capacity)
        return false;
    if (entry == entries + count)
    {
        ++count;
        memcpy(entry->id, uploaded.lms + lms::keyIdAt, sizeof(entry->id));
        entry->next = 0;
    }
    entry->next = std::max(entry->next, uploaded.next);
    memcpy(lms, uploaded.lms, sizeof(lms));
    return true;
}

bool KeyBook::current(Key &out) const
{
    const Entry *const entry = const_cast<KeyBook *>(this)->entryOf(lms);
    if (entry == entries + count || !lms::height(lms))
        return false;
    memcpy(out.lms, lms, sizeof(lms));
    out.next = entry->next;
    return true;
}

void KeyBook::advance(uint32_t next)
{
    Entry *const entry = entryOf(lms);
    if (entry != entries + count)
        entry->next = std::max(entry->next, next);
}

bool readPart(const char *text, uint32_t &index, Part &out)
{
    if (text[0] != '#' || !readNumber(text + 1, 3, index))
        return false;
    const char kind = text[4];
    const bool signature = kind >= 'A' && kind < static_cast<char>('A' + signatureParts);
    out.last = kind >= '0' && kind < static_cast<char>('0' + commandParts);
    if (!signature && !out.last && !(kind >= 'a' && kind < static_cast<char>('a' + commandParts - 1)))
        return false;
    out.number = static_cast<uint8_t>(signature ? commandParts + (kind - 'A') : kind - (out.last ? '0' : 'a'));
    text += 5;
    const size_t size = strnlen(text, partChars + 1);
    if (!size || size > partChars)
        return false;
    for (size_t i = 0; i < size; ++i)
    {
        const char c = text[i];
        if (signature ? c < '!' || c > 'u' : c < ' ' || c > '}' || c == '{' || c == '|')
            return false;
    }
    // Commands start with "AT", which keeps chat such as "#1000 is mine" out.
    uint32_t number;
    if (!out.number && (!readNumber(text, expiryChars, number) || !readNumber(text + expiryChars, checkChars, number) ||
                        strncmp(text + headChars, "AT", 2)))
        return false;
    // Spaces at the end of a message get lost on the way. Only the last
    // command part may be short, so any other one is filled up again.
    memset(out.text, ' ', partChars);
    memcpy(out.text, text, size);
    out.size = static_cast<uint8_t>(signature || out.last ? size : partChars);
    return true;
}

bool checksumFits(const char *commands, size_t size, const char *signature, size_t signatureSize)
{
    uint8_t hash[32];
    uint32_t check;
    lms::sha256({{commands, expiryChars}, {commands + headChars, size - headChars}, {signature, signatureSize}}, hash);
    return readNumber(commands + expiryChars, checkChars, check) &&
           check == (uint32_t{hash[0]} << 24 | hash[1] << 16 | hash[2] << 8 | hash[3]) >> 2;
}

size_t Receiver::Batch::find(unsigned number, bool last, size_t from) const
{
    while (from < count && (parts[from].number != number || parts[from].last != last))
        ++from;
    return from;
}

void Receiver::Batch::remove(size_t at)
{
    const unsigned number = parts[at].number;
    --count;
    memmove(&parts[at], &parts[at + 1], (count - at) * sizeof(Part));
    if (find(number, false, 0) == count && find(number, true, 0) == count)
        held &= ~bit(number);
}

// Another version of a part can always come in. If there are too many, the
// oldest version of the part with the most versions goes. A sender who repeats
// the right parts gets them in, however many wrong ones came before.
void Receiver::Batch::makeRoom(unsigned number)
{
    if (!(held & bit(number)) || count < __builtin_popcount(held) + spareParts)
        return;
    uint8_t versions[commandParts + signatureParts] = {};
    ++versions[number];
    for (size_t i = 0; i < count; ++i)
        ++versions[parts[i].number];
    const unsigned most = std::max_element(versions, versions + sizeof(versions)) - versions;
    size_t oldest = 0;
    while (parts[oldest].number != most)
        ++oldest;
    remove(oldest);
}

void Receiver::Batch::missing(uint32_t signatureAll, char *out) const
{
    const char *const start = out;
    int last = -1, highest = -1;
    for (size_t i = 0; i < count; ++i)
    {
        if (parts[i].last)
            last = std::max<int>(last, parts[i].number);
        else if (parts[i].number < commandParts)
            highest = std::max<int>(highest, parts[i].number);
    }
    // "z" is the last command part, whichever number it has.
    for (int i = 0; i < std::max(last, highest); ++i)
        if (find(i, false, 0) == count)
            *out++ = static_cast<char>('a' + i);
    if (last < 0)
        *out++ = 'z';
    for (unsigned i = commandParts; i < commandParts + signatureParts; ++i)
        if (signatureAll & ~held & bit(i))
            *out++ = static_cast<char>('A' + i - commandParts);
    if (out == start)
        *out++ = '*';
    *out = 0;
}

Receiver::Receiver(const Key &trusted, const char *deviceId, IndexStore &indexStore)
    : key(trusted), store(indexStore), height(lms::height(trusted.lms)),
      signatureLength(height ? lms::signatureSize(height) / 4 * 5 : 0),
      signatureAll((bit((signatureLength + partChars - 1) / partChars) - 1) << commandParts)
{
    snprintf(device, sizeof(device), "%s", deviceId);
    if (strlen(device) != deviceIdSize - 1)
        height = 0; // Accept nothing without an identity to check against.
}

Receiver::Batch *Receiver::batchFor(bool own, const char *sender, uint32_t index, uint32_t now)
{
    // A stranger can only take the places that are for everybody. Within them
    // a batch that makes progress keeps its place, and otherwise the one with
    // the fewest parts goes first.
    Batch *place = nullptr;
    for (Batch *batch = batches + (own ? 0 : ownPlaces); batch != batches + places; ++batch)
    {
        if (batch->used && batch->index == index && !strcmp(batch->sender, sender))
            return batch;
        if (batch->used && now - batch->progress < staleAfter)
            continue;
        const auto worth = [now](const Batch &b) { return b.used ? 1 + __builtin_popcount(b.held) : 0; };
        if (!place || worth(*batch) < worth(*place) ||
            (worth(*batch) == worth(*place) && place->used && now - batch->progress > now - place->progress))
            place = batch;
    }
    if (place)
    {
        *place = {};
        place->used = true;
        place->own = own;
        strcpy(place->sender, sender);
        place->index = index;
        place->started = place->heard = place->progress = now;
    }
    return place;
}

Receiver::Taken Receiver::receive(const char *station, const char *from, const char *text, uint32_t now)
{
    Part part;
    uint32_t index;
    char sender[callSize], mycall[callSize];
    if (!height || !readCall(station, mycall) || !readCall(from, sender) || !readPart(text, index, part) || index < key.next ||
        index >> height)
        return Taken::Chat;
    if (part.number >= commandParts)
    {
        const size_t start = (part.number - commandParts) * partChars;
        if (start >= signatureLength || part.size != std::min(signatureLength - start, partChars))
            return Taken::Chat;
    }

    Batch *const batch = batchFor(sameStation(sender, mycall), sender, index, now);
    if (!batch)
        return Taken::Dropped;
    batch->heard = now;
    for (size_t i = 0; (i = batch->find(part.number, part.last, i)) < batch->count; ++i)
        if (batch->parts[i].size == part.size && !memcmp(batch->parts[i].text, part.text, part.size))
        {
            // Repeated, so it is the newest version again.
            std::rotate(batch->parts + i, batch->parts + i + 1, batch->parts + batch->count);
            return Taken::Yes;
        }
    batch->makeRoom(part.number);
    batch->parts[batch->count++] = part;
    batch->changed = true;
    if (!(batch->held & bit(part.number)))
    {
        batch->held |= bit(part.number);
        batch->progress = now;
        batch->unheard = 0;
    }
    return Taken::Yes;
}

size_t Receiver::match(const Batch &batch, size_t &head)
{
    if (signatureAll & ~batch.held)
        return 0;
    const unsigned signatures = __builtin_popcount(signatureAll);
    for (unsigned commands = 1; commands <= commandParts; ++commands)
    {
        // Walk through all combinations with one version of every part.
        uint8_t pick[commandParts + signatureParts];
        size_t size = 0, from = 0;
        for (int at = 0; at >= 0;)
        {
            if (at < static_cast<int>(commands + signatures))
            {
                const bool command = at < static_cast<int>(commands), last = at + 1 == static_cast<int>(commands);
                const size_t found = batch.find(command ? at : at - commands + commandParts, last, from);
                if (found < batch.count)
                {
                    const Part &part = batch.parts[found];
                    memcpy(command ? commandText + at * partChars : signatureText + (at - commands) * partChars, part.text, part.size);
                    if (last)
                        size = at * partChars + part.size;
                    pick[at++] = static_cast<uint8_t>(found);
                    from = 0;
                    continue;
                }
            }
            else if (checksumFits(commandText, size, signatureText, signatureLength))
            {
                head = pick[0];
                return size;
            }
            if (--at >= 0)
                from = pick[at] + 1;
        }
    }
    return 0;
}

bool Receiver::verify(const Batch &batch, size_t size)
{
    uint32_t expiry;
    readNumber(commandText, expiryChars, expiry);
    // What was signed: label, device, sender, index, expiry and commands, one per line.
    char message[sizeof(label) + deviceIdSize + callSize + 20 + commandChars];
    const size_t start = snprintf(message, sizeof(message), "%s\n%s\n%s\n%u\n%u\n", label, device, batch.sender,
                                  static_cast<unsigned>(batch.index), static_cast<unsigned>(expiry));
    size -= headChars;
    memcpy(message + start, commandText + headChars, size);
    return decode(signatureText, signatureLength) &&
           lms::verify(key.lms, batch.index, reinterpret_cast<uint8_t *>(signatureText), message, start + size);
}

// Asks and reports of a wrong signature go to senders nobody has checked.
bool Receiver::mayAnswer(bool own, uint32_t now)
{
    auto &answered = answers[own];
    if (now - answered.since >= 60 * 60000)
        answered = {now, 0};
    return answered.count < answerLimit && ++answered.count;
}

Event Receiver::poll(uint32_t now, uint32_t unixTime)
{
    Event event;
    for (Batch &batch : batches)
    {
        if (!batch.used)
            continue;
        event.index = batch.index;
        strcpy(event.sender, batch.sender);
        if (batch.waiting && static_cast<int32_t>(now - batch.checkAfter) >= 0)
            batch.waiting = false;

        if (batch.changed && !batch.waiting)
        {
            size_t head;
            const size_t size = match(batch, head);
            if (!size)
                batch.changed = false;
            if (!size && !(signatureAll & ~batch.held))
            {
                batch.waiting = true;
                batch.checkAfter = now + matchGap;
            }
            if (size && verify(batch, size))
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
                // A refused batch is used up as well. The clock could be lost later.
                uint32_t expiry;
                readNumber(commandText, expiryChars, expiry);
                if (!expiry) // Signed for a device that never knows the time.
                    event.kind = Event::Kind::Run;
                else if (!unixTime)
                    event.kind = Event::Kind::NoClock;
                else
                    event.kind = unixTime / 3600 >= expiry ? Event::Kind::Expired : Event::Kind::Run;
                memcpy(event.text, commandText + headChars, size - headChars);
                for (size_t i = 0; i < lms::keyIdSize; ++i)
                    snprintf(event.scope + 2 * i, 3, "%02x", key.lms[lms::keyIdAt + i]);
                snprintf(event.scope + 2 * lms::keyIdSize, sizeof(event.scope) - 2 * lms::keyIdSize, "\n%s\n%u\n", device,
                         static_cast<unsigned>(batch.index));
                return event;
            }
            if (size)
            {
                // This first part has the checksum of a wrong combination.
                // Another version of it may still be the right one.
                batch.remove(head);
                batch.unheard = unheardLimit; // Do not ask for it. A new part ends this.
                batch.waiting = true;
                batch.checkAfter = now + verifyGap;
                if (!batch.told && mayAnswer(batch.own, now))
                {
                    event.kind = Event::Kind::WrongSignature;
                    batch.told = true;
                    return event;
                }
                return Event{};
            }
        }

        if (now - batch.progress >= silenceLimit || now - batch.started >= lifeLimit)
            batch.used = false;
        else if (batch.asked < askLimit && batch.unheard < unheardLimit && now - batch.heard >= askAfter << batch.unheard &&
                 2 * __builtin_popcount(batch.held & signatureAll) >= __builtin_popcount(signatureAll) && mayAnswer(batch.own, now))
        {
            // With half of the parts here, a stranger cannot make this device
            // send more than it was sent.
            ++batch.asked;
            ++batch.unheard;
            batch.heard = now;
            batch.missing(signatureAll, event.text);
            event.kind = Event::Kind::Ask;
            return event;
        }
    }
    return Event{};
}
} // namespace fw::signed_at
