#include "plain_commands.h"

#include <algorithm>
#include <cstring>

namespace fw::signed_at {
namespace {
// Commands start with "AT", which stands alone or before a '+' or a separator.
bool isCommand(std::string_view text)
{
    return text.substr(0, 2) == "AT" && (text.size() == 2 || text[2] == '+' || text[2] == separator);
}

// FNV-1a. A collision only loses a message.
uint64_t hashOf(std::initializer_list<std::string_view> texts)
{
    uint64_t hash = 0xcbf29ce484222325;
    const auto add = [&](uint8_t byte) { hash = (hash ^ byte) * 0x100000001b3; };
    for (const std::string_view text : texts)
    {
        for (const char c : text)
            add(static_cast<uint8_t>(c));
        add(0);
    }
    return hash;
}
} // namespace

void Allowance::empty(uint32_t now)
{
    left = 0;
    since = now;
}

uint32_t Allowance::wait(uint32_t now)
{
    const uint32_t more = (now - since) / gap;
    if (left + more >= burst)
    {
        left = burst;
        since = now;
        return 0;
    }
    left += more;
    since += more * gap;
    return left ? 0 : gap - (now - since);
}

void PlainLimits::empty(uint32_t now)
{
    writes.empty(now);
    restarts.empty(now);
}

uint32_t PlainLimits::take(bool write, bool restart, uint32_t now)
{
    const uint32_t time = std::max(write ? writes.wait(now) : 0, restart ? restarts.wait(now) : 0);
    if (time)
        return time;
    if (write)
        writes.take();
    if (restart)
        restarts.take();
    return 0;
}

void PlainLimits::giveBack(bool write, bool restart)
{
    if (write)
        writes.giveBack();
    if (restart)
        restarts.giveBack();
}

bool readPlainConfirmation(std::string_view text, uint32_t &trial)
{
    if (text.size() != 4 || text.substr(0, 3) != "AT!" || text[3] < '0' || text[3] > '9')
        return false;
    trial = text[3] - '0';
    return true;
}

Receiver::Taken PlainReceiver::receive(const char *from, std::string_view text, std::string_view number, uint32_t now)
{
    while (!text.empty() && text.back() == ' ')
        text.remove_suffix(1);
    uint32_t confirmed = 0;
    const bool confirmation = readPlainConfirmation(text, confirmed);
    char call[callSize];
    if ((!confirmation && !isCommand(text)) || text.size() >= sizeof(commands) || !readCall(from, call))
        return Receiver::Taken::Chat;

    const uint64_t hash = hashOf({call, number, text});
    for (const Heard &last : heard)
        if (last.lasts && last.hash == hash && now - last.at < last.lasts)
            return Receiver::Taken::Yes;
    if (waiting || messages.wait(now))
        return Receiver::Taken::Dropped;

    messages.take();
    heard[oldest] = {hash, now, number.empty() ? unnumberedRepeat : numberedRepeat};
    oldest = (oldest + 1) % kept;
    waiting = true;
    confirms = confirmation;
    trial = confirmed;
    strcpy(sender, call);
    memcpy(commands, text.data(), text.size());
    commands[text.size()] = 0;
    return Receiver::Taken::Yes;
}

Event PlainReceiver::poll(bool ready)
{
    Event event;
    if (!waiting || !(ready || confirms))
        return event;
    waiting = false;
    event.kind = confirms ? Event::Kind::Confirmed : Event::Kind::Run;
    event.source = Source::Plain;
    event.index = trial;
    strcpy(event.sender, sender);
    strcpy(event.text, commands);
    return event;
}
} // namespace fw::signed_at
