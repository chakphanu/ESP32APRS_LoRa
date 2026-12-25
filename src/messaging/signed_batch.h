#pragma once

#include "lms.h"

// Collects signed AT commands that arrive in pieces as APRS messages. It
// releases them once, after the signature is valid and its index is stored.
// Has no I/O and no clock of its own. One owner calls it at a time.
//
// A message is "#", 3 base 32 digits for the index, a letter for the part, and
// up to 62 characters. Parts A to R are the signature, in Ascii85. Parts a to c
// and one of 0 to 3 are the commands in readable text; the digit marks the last
// part and tells how many come before it. Before the first command come 4 base
// 32 digits, the hour since 1970 at which the batch expires, and 6 more, a
// checksum of all parts.
//
// Anybody can send parts with the callsign of somebody else. So nothing that
// arrives first shuts out what comes later: other versions of a part stay side
// by side, the checksum finds the ones that belong together, and only then is
// the signature checked. The checksum gives no security by itself.
// See docs/firmware/signed-at.md.
namespace fw::signed_at {
constexpr size_t partChars = 62;
constexpr size_t commandParts = 4;
constexpr size_t expiryChars = 4;
constexpr size_t checkChars = 6;
constexpr size_t headChars = expiryChars + checkChars;
constexpr size_t commandChars = partChars * commandParts - headChars;
constexpr size_t signatureChars = lms::signatureSize(lms::maxHeight) / 4 * 5;
constexpr size_t signatureParts = (signatureChars + partChars - 1) / partChars;
constexpr size_t callSize = 10;
constexpr size_t deviceIdSize = 13;
constexpr char separator = '^'; // Between commands. No command may contain it.
constexpr char base32Digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV";

constexpr uint32_t askAfter = 30000;          // Silence before asking for parts, doubled without a new part.
constexpr unsigned askLimit = 6;              // Per batch. Fewer than the parts it takes to be asked.
constexpr unsigned unheardLimit = 4;          // Requests without a new part after them.
constexpr unsigned answerLimit = 30;          // Unsigned answers per hour, for each group of senders.
constexpr uint32_t staleAfter = 60000;        // Without a new part, a batch can lose its place to another.
constexpr uint32_t silenceLimit = 10 * 60000; // A batch without a new part ends.
constexpr uint32_t lifeLimit = 60 * 60000;    // A batch ends in any case.
constexpr uint32_t matchGap = 5000;           // After parts that do not belong together, per batch.
constexpr uint32_t verifyGap = 10000;         // After a wrong signature, per batch.
constexpr unsigned places = 4;                // Batches at the same time.
constexpr unsigned ownPlaces = 2;             // Of these, only for stations with the callsign of this device.
constexpr unsigned spareParts = 6;            // Other versions of parts, per batch. At most 2^6 combinations.

struct Key
{
    uint8_t lms[lms::publicKeySize];
    uint32_t next; // Every index below this one is used up.
};

// Read the line that "signed_at.py export" prints.
bool readKey(const char *line, Key &out);

// What a device keeps in flash, as one record: the key in use, and the next
// index of every key it ever had. A key that comes back, from an old export
// or after another key, must not make used signatures valid again.
struct KeyBook
{
    static constexpr uint8_t currentVersion = 1;
    static constexpr size_t capacity = 16;

    uint8_t version = currentVersion;
    uint8_t count = 0;
    uint8_t reserved[2] = {};
    uint8_t lms[lms::publicKeySize] = {}; // The key in use, or zeros for none.
    struct Entry
    {
        uint8_t id[lms::keyIdSize];
        uint32_t next;
    } entries[capacity] = {};

    // False for a record that is damaged or from another version. Refuse to
    // work with it. It must not count as an empty one.
    bool valid() const;
    // Use an uploaded key. False if the book is full: nothing is forgotten.
    bool install(const Key &uploaded);
    // Use no key. The next index of each key stays.
    void retire();
    bool current(Key &out) const;
    bool inUse() const;
    // Every index of the key in use below next is used up.
    void advance(uint32_t next);

private:
    Entry *entryOf(const uint8_t *key);
};

// Saves the next index where it survives a power cut. False if not certain.
class IndexStore
{
public:
    virtual bool save(uint32_t next) = 0;

protected:
    ~IndexStore() = default;
};

// Who vouches for commands: a valid signature, or nobody. See plain_commands.h.
enum class Source : uint8_t { Signed, Plain };

struct Event
{
    Source source = Source::Signed;
    // The last two come from a Confirmation, the others from a Receiver. A
    // PlainReceiver sends Run and Confirmed.
    enum class Kind { None, Ask, WrongSignature, NotStored, Expired, NoClock, Run, Confirmed, NotConfirmed } kind = Kind::None;
    uint32_t index = 0; // Plain and Confirmed: the number of the trial. Plain and Run: not used.
    char sender[callSize] = {};
    // Run: the commands with separators. Ask: the letters of the missing
    // parts, or "*" for all because some have a wrong version.
    char text[commandChars + 1] = {};
    // Run: the key, the device and the index, one per line.
    char scope[2 * lms::keyIdSize + 1 + deviceIdSize + 6] = {};
};

// One message of a batch.
struct Part
{
    uint8_t number; // Command parts 0 to 3, then the signature.
    bool last;      // The last command part.
    uint8_t size;
    char text[partChars];
};
// False if text is not a part. A lost space at the end is put back.
bool readPart(const char *text, uint32_t &index, Part &out);
// The checksum in the head is right. commands has the head in front.
bool checksumFits(const char *commands, size_t size, const char *signature, size_t signatureSize);

class Receiver
{
public:
    // device is the identity from writeDeviceId(). A signature is valid for
    // one device, also after a change of its callsign.
    Receiver(const Key &key, const char *device, IndexStore &store);

    // Offer the text of a message to station, the present callsign of this
    // device, without its number. Chat is not part of a batch that can still
    // run. A dropped part must not be acknowledged: there is no place for it.
    enum class Taken { Chat, Yes, Dropped };
    Taken receive(const char *station, const char *sender, const char *text, uint32_t now);

    // Call after receive() and every second. Checks at most one signature.
    // unixTime is 0 while the clock of the device is not set. Only batches
    // without an expiry run then.
    Event poll(uint32_t now, uint32_t unixTime);

    uint32_t next() const { return key.next; }

private:
    struct Batch
    {
        bool used, own;
        bool changed;             // A new version came since the last check.
        bool told;                // A wrong signature was reported.
        bool waiting;             // No check before checkAfter.
        uint8_t asked, unheard;   // Requests sent: all, and since the last new part.
        uint8_t count;
        char sender[callSize];
        uint32_t index, started, checkAfter;
        uint32_t heard, progress; // The last part or request, and the last part that was missing.
        uint32_t held;            // Mask of part numbers.
        Part parts[commandParts + signatureParts + spareParts]; // The one that came last is at the end.

        size_t find(unsigned number, bool last, size_t from) const;
        void remove(size_t at);
        void makeRoom(unsigned number);
        void missing(uint32_t signatureAll, char *out) const;
    };

    Batch *batchFor(bool own, const char *sender, uint32_t index, uint32_t now);
    // Puts parts that belong together into commandText and signatureText.
    // Returns the size of commandText, or 0. head is the first command part.
    size_t match(const Batch &batch, size_t &head);
    bool verify(const Batch &batch, size_t size);
    bool mayAnswer(bool own, uint32_t now);

    Key key;
    char device[deviceIdSize];
    IndexStore &store;
    unsigned height;
    size_t signatureLength; // Characters.
    uint32_t signatureAll;  // Mask of all signature parts.
    Batch batches[places] = {};
    struct { uint32_t since; unsigned count; } answers[2] = {};
    char commandText[partChars * commandParts + 1];
    char signatureText[signatureParts * partChars]; // verify() decodes it in place.
};

// The canonical form: upper case, no spaces around it, no "-0".
bool readCall(const char *text, char out[callSize]);

// The public identity of a device: its factory MAC address in 12 hex digits.
// It is unique and no setting changes it.
void writeDeviceId(uint64_t mac, char out[deviceIdSize]);

// The 3 digits of an index. Write adds a terminator, read ignores what follows.
void writeIndex(uint32_t index, char out[4]);
bool readIndex(const char *text, uint32_t &out);
} // namespace fw::signed_at
