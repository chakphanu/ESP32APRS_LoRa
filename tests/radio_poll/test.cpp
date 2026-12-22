// Runs single poll cases against the fake HAL of tests/radio_oracle and
// asserts on the result, where the oracle only compares whole traces.
#define main oracle_main
#include "oracle.cpp"
#undef main
#include <map>

#ifdef RF2
static constexpr int radioCount = 2;
#else
static constexpr int radioCount = 1;
#endif

// Completes `first`, then replaces it by the shorter `next` after the poll
// has read the length of `first`.
static void receiveReplaced(int channel, const Bytes &first, const Bytes &next)
{
    radios[channel - 1].rxNext = next;
    inject(channel, first, false);
    poll("shorter packet lands between the two reads");
}

// A LoRa text line has no FCS, so a stale tail would reach the application.
static void loraStaleTail()
{
    configure(RF_MODE_LoRa, RF_SX1262, false, false);
    init();
    for (int channel = 1; channel <= radioCount; channel++)
    {
        inject(channel, prefixPacket(secondPacket), false);
        poll("reference");
        const Bytes expected = lastBody;
        receiveReplaced(channel, prefixPacket(longPacket), prefixPacket(secondPacket));
        assert(lastBody == expected);
        // The longer packet itself must not be what the test compares.
        inject(channel, prefixPacket(longPacket), false);
        poll("long packet");
        assert(lastBody != expected);
        receiveReplaced(channel, prefixPacket(longPacket), prefixPacket(secondPacket));
        assert(lastBody == expected);
    }
}

// The AIS decoder walks through every message in the buffer. The first packet
// here, once decoded in place, leaves a complete message where the shorter
// one ends.
static void aisStaleTail()
{
    configure(RF_MODE_AIS, RF_SX1262, false, false);
    init();
    Bytes message = fixtureAis();
    message.pop_back(); // Padding: the next message follows the closing flag.
    Bytes left(message.size());
    // NRZI carries no polarity: continue from the level the message ends on.
    const uint8_t level = message.back() & 1 ? 0xff : 0;
    for (const uint8_t b : message)
        left.push_back(b ^ level);
    const Bytes first = transform(left, true, false);
    for (int channel = 1; channel <= radioCount; channel++)
    {
        inject(channel, first, false);
        poll("leaves a message behind");
        const int before = rxCallbacks;
        receiveReplaced(channel, first, message);
        assert(rxCallbacks == before + 1);
    }
}

static const std::map<std::string, void (*)()> cases{
    {"lora-stale-tail", loraStaleTail},
    {"ais-stale-tail", aisStaleTail},
};

int main(int argc, char **argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2)
    {
        for (const auto &entry : cases)
            puts(entry.first.c_str());
        return 0;
    }
    cases.at(argv[1])();
    return 0;
}
