#include "batch_sender.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

namespace fw::signed_at {
namespace {
constexpr uint32_t bit(unsigned n) { return uint32_t{1} << n; }

// "FROM>PATH::TARGET   :TEXT". False if it is not a message packet.
bool readPacket(char *line, char from[callSize], char to[callSize], char *&text)
{
    char *const path = strchr(line, '>');
    char *const address = path ? strstr(path, "::") : nullptr;
    if (!address || strlen(address) < 12 || address[11] != ':')
        return false;
    *path = address[11] = 0;
    text = address + 12;
    return readCall(line, from) && readCall(address + 2, to);
}
} // namespace

PasteError BatchSender::load(const char *text, size_t size, const char *target, const char *mycall, unsigned &line)
{
    line = 0;
    if (busy())
        return PasteError::Busy;
    // The user may still have to confirm the last batch.
    std::unique_ptr<BatchSender> next(new (std::nothrow) BatchSender);
    if (!next)
        return PasteError::NoMemory;
    const PasteError error = next->read(text, size, target, mycall, line);
    if (error == PasteError::None)
        *this = *next;
    return error;
}

PasteError BatchSender::read(const char *text, size_t size, const char *target, const char *mycall, unsigned &line)
{
    if (size > pasteLimit)
        return PasteError::TooLong;
    char wanted[callSize] = "";
    if (!readCall(mycall, own))
        return PasteError::WrongSender;
    if (*target && !readCall(target, wanted))
        return PasteError::WrongTarget;

    int last = -1;
    const char *const end = text + size;
    for (unsigned number = 1; text < end; ++number)
    {
        const char *const stop = std::find(text, end, '\n');
        char buffer[160];
        size_t length = stop - text;
        line = number;
        if (length && text[length - 1] == '\r')
            --length;
        if (length >= sizeof(buffer))
            return PasteError::NotAPart;
        memcpy(buffer, text, length);
        buffer[length] = 0;
        text = stop + (stop != end);
        char *content = buffer;
        if (!content[strspn(content, " \t")])
            continue;

        char from[callSize] = "", address[callSize] = "";
        Part part;
        uint32_t partIndex;
        if ((*content != '#' && !readPacket(buffer, from, address, content)) || !readPart(content, partIndex, part))
            return PasteError::NotAPart;
        if (*from && strcmp(from, own))
            return PasteError::WrongSender;
        if (*address && *wanted && strcmp(address, wanted))
            return have ? PasteError::TwoBatches : PasteError::WrongTarget;
        if (*address)
            strcpy(wanted, address);
        if (have && partIndex != index)
            return PasteError::TwoBatches;
        index = partIndex;
        Part &place = parts[part.number];
        if (have & bit(part.number))
        {
            if (place.last != part.last || place.size != part.size || memcmp(place.text, part.text, part.size))
                return PasteError::TwoVersions;
            continue;
        }
        if (part.last && last >= 0)
            return PasteError::TwoVersions;
        if (part.last)
            last = part.number;
        have |= bit(part.number);
        place = part;
    }
    line = 0;
    if (!have)
        return PasteError::NoParts;
    if (!*wanted || !strcmp(wanted, own))
        return PasteError::WrongTarget;

    // All commands up to the last one, and a signature of one of the two lengths.
    const uint32_t commands = have & (bit(commandParts) - 1), signature = have >> commandParts;
    size_t signatureSize = 0;
    for (const unsigned height : {5u, 10u})
    {
        const size_t chars = lms::signatureSize(height) / 4 * 5, count = (chars + partChars - 1) / partChars;
        if (signature == bit(count) - 1 && parts[commandParts + count - 1].size == chars - (count - 1) * partChars)
            signatureSize = chars;
    }
    if (last < 0 || commands != bit(last + 1) - 1 || !signatureSize)
        return PasteError::MissingPart;

    std::unique_ptr<char[]> joined(new (std::nothrow) char[(commandParts + signatureParts) * partChars]());
    if (!joined)
        return PasteError::NoMemory;
    char *const start = joined.get(), *const second = start + commandParts * partChars;
    for (int i = 0; i <= last; ++i)
        memcpy(start + i * partChars, parts[i].text, partChars);
    for (unsigned i = 0; i < signatureParts; ++i)
        memcpy(second + i * partChars, parts[commandParts + i].text, partChars);
    if (!checksumFits(start, last * partChars + parts[last].size, second, signatureSize))
        return PasteError::WrongChecksum;

    lastCommand = static_cast<uint8_t>(last);
    trial = trialHash(start + headChars);
    strcpy(to, wanted);
    state = State::Loaded;
    return PasteError::None;
}

bool BatchSender::start(uint32_t pace, uint32_t now)
{
    if (busy() || state == State::Empty)
        return false;
    gap = std::min(std::max(pace, minPace), maxPace);
    state = State::Sending;
    pending = have;
    requests = 0;
    rounds = 1;
    sent = 0;
    changed = false;
    answer[0] = 0;
    started = now;
    lastSent = now - gap;
    return true;
}

PasteError BatchSender::confirm(const char *text, size_t size, uint32_t now)
{
    if (busy())
        return PasteError::Busy;
    if (state == State::Empty || state == State::Loaded)
        return PasteError::NoParts;
    char buffer[160], from[callSize], address[callSize];
    while (size && strchr(" \t\r\n", *text))
        ++text, --size;
    while (size && strchr(" \t\r\n", text[size - 1]))
        --size;
    if (size >= sizeof(buffer))
        return PasteError::NotAPart;
    memcpy(buffer, text, size);
    buffer[size] = 0;
    char *content = buffer;
    const bool packet = *content != '#';
    uint32_t number;
    const char *found;
    if ((packet && !readPacket(buffer, from, address, content)) || !readConfirmation(content, number, found))
        return PasteError::NotAPart;
    if (packet && strcmp(from, own))
        return PasteError::WrongSender;
    if (packet && strcmp(address, to))
        return PasteError::WrongTarget;
    if (number != index)
        return PasteError::TwoBatches;
    if (!changed)
        return PasteError::TooEarly;
    strcpy(secret, found);
    confirms = 0;
    answer[0] = 0;
    started = now;
    lastSent = now - confirmGap;
    state = State::Confirming;
    return PasteError::None;
}

void BatchSender::finish(State result, uint32_t now)
{
    state = result;
    pending = 0;
    ended = now;
}

void BatchSender::cancel(uint32_t now)
{
    if (busy())
        finish(State::Cancelled, now);
}

bool BatchSender::poll(uint32_t now, bool txIdle, char out[replyChars + 1])
{
    if (!busy())
        return false;
    if (now - started >= sendLimit)
    {
        finish(State::NoAnswer, now);
        return false;
    }
    if (state == State::Confirming)
    {
        if (!txIdle || now - lastSent < confirmGap)
            return false;
        if (confirms >= confirmLimit)
        {
            finish(State::NoAnswer, now);
            return false;
        }
        char digits[4];
        writeIndex(index, digits);
        snprintf(out, replyChars + 1, "#%s!%s", digits, secret);
        ++confirms;
        ++sent;
        lastSent = now;
        return true;
    }
    if (state == State::Waiting)
    {
        if (now - lastSent < answerWait)
            return false;
        if (rounds >= roundLimit)
        {
            finish(State::NoAnswer, now);
            return false;
        }
        // Not even a request came. Perhaps too little arrived to make one.
        ++rounds;
        pending = have;
        state = State::Sending;
    }
    if (!txIdle || now - lastSent < gap)
        return false;
    if (sent >= sendFactor * __builtin_popcount(have))
    {
        finish(State::NoAnswer, now);
        return false;
    }

    const unsigned number = __builtin_ctz(pending);
    const Part &part = parts[number];
    char digits[4];
    writeIndex(index, digits);
    const char kind = static_cast<char>(number >= commandParts ? 'A' + number - commandParts : (part.last ? '0' : 'a') + number);
    snprintf(out, replyChars + 1, "#%s%c%.*s", digits, kind, static_cast<int>(part.size), part.text);
    pending &= pending - 1;
    ++sent;
    lastSent = now;
    if (!pending)
        state = State::Waiting;
    return true;
}

bool BatchSender::receive(const char *from, const char *text, uint32_t now)
{
    char sender[callSize];
    uint32_t number;
    // An answer can also come after the end, for example the second one of a trial.
    if (state == State::Empty || state == State::Loaded || !readCall(from, sender) || strcmp(sender, to) || text[0] != '#' ||
        !readIndex(text + 1, number) || number != index || (text[4] != ' ' && text[4] != '?'))
        return false;
    if (text[4] == ' ')
    {
        // Repeats of the first answers may still come. They must not hide a later one.
        const bool confirmed = !strcmp(text + 5, "CONFIRMED"), announced = !strncmp(text + 5, "TRIAL", 5);
        if (!confirmed && (!strcmp(answer, "CONFIRMED") || (*answer && announced)))
            return true;
        changed = changed || !announced;
        snprintf(answer, sizeof(answer), "%s", text + 5);
        if (state == State::Confirming && !confirmed)
            return true;
        const bool ran = (answer[0] >= '0' && answer[0] <= '9' && !strstr(answer, "NOT ALLOWED")) || announced || confirmed;
        if (busy())
            finish(ran ? State::Answered : State::Refused, now);
        else
            state = ran ? State::Answered : State::Refused;
        return true;
    }

    uint32_t wanted = 0;
    for (const char *c = text + 5; *c; ++c)
    {
        if (*c == '*')
            wanted = have;
        else if (*c == 'z')
            wanted |= bit(lastCommand);
        else if (*c >= 'a' && *c < static_cast<char>('a' + lastCommand))
            wanted |= bit(*c - 'a');
        else if (*c >= 'A' && *c < static_cast<char>('A' + signatureParts))
            wanted |= bit(commandParts + (*c - 'A')) & have;
    }
    if (busy() && state != State::Confirming && wanted)
    {
        ++requests;
        pending |= wanted;
        state = State::Sending;
    }
    return true;
}

BatchSender::Progress BatchSender::progress(uint32_t now) const
{
    const bool ran = state != State::Empty && state != State::Loaded;
    return {state, index, static_cast<uint8_t>(__builtin_popcount(have)), static_cast<uint8_t>(__builtin_popcount(pending)),
            requests, sent, ran ? ((busy() ? now : ended) - started) / 1000 : 0, answer,
            trial && changed && !busy() && strcmp(answer, "CONFIRMED")};
}
} // namespace fw::signed_at
