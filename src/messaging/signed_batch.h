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
// 32 digits: the hour since 1970 at which the batch expires.
// See doc/firmware-signed-at.md.
namespace fw::signed_at {
constexpr size_t partChars = 62;
constexpr size_t commandParts = 4;
constexpr size_t expiryChars = 4;
constexpr size_t commandChars = partChars * commandParts - expiryChars;
constexpr size_t signatureChars = lms::signatureSize(lms::maxHeight) / 4 * 5;
constexpr size_t signatureParts = (signatureChars + partChars - 1) / partChars;
constexpr size_t callSize = 10;
constexpr size_t deviceIdSize = 13;
constexpr char separator = '^'; // Between commands. No command may contain it.

constexpr uint32_t askAfter = 90000;          // Silence before asking for missing parts, doubled each time.
constexpr unsigned askLimit = 3;
constexpr uint32_t silenceLimit = 10 * 60000; // A batch without a new part ends.
constexpr uint32_t lifeLimit = 60 * 60000;    // A batch ends in any case.
constexpr uint32_t verifyGap = 10000;         // After a wrong signature, per sender group.
constexpr unsigned verifyLimit = 3;           // Per batch.

struct Key
{
    uint8_t lms[lms::publicKeySize];
    uint32_t next; // Every index below this one is used up.
};

// Read the line that "signed_at.py export" prints.
bool readKey(const char *line, Key &out);

// The key to keep when the owner uploads one. Uploading the same key again
// must never make used signatures valid again.
Key replaceKey(const Key &current, const Key &uploaded);

// Saves the next index where it survives a power cut. False if not certain.
class IndexStore
{
public:
    virtual bool save(uint32_t next) = 0;

protected:
    ~IndexStore() = default;
};

struct Event
{
    enum class Kind { None, Ask, WrongSignature, NotStored, Expired, Run } kind = Kind::None;
    uint32_t index = 0;
    char sender[callSize] = {};
    // Run: the commands with separators. Ask: the letters of the missing parts.
    char text[commandChars + 1] = {};
};

class Receiver
{
public:
    // device is the identity from writeDeviceId(). A signature is valid for
    // one device, also after a change of its callsign.
    Receiver(const Key &key, const char *device, IndexStore &store);

    // Offer the text of a message to station, the present callsign of this
    // device, without its number. False if it is not part of a batch that can
    // still run, so it is ordinary chat.
    bool receive(const char *station, const char *sender, const char *text, uint32_t now);

    // Call after receive() and every few seconds. Checks at most one signature.
    // unixTime is 0 while the clock of the device is not set. Batches do not
    // expire then.
    Event poll(uint32_t now, uint32_t unixTime);

    uint32_t next() const { return key.next; }

private:
    struct Batch
    {
        bool used;
        char sender[callSize];
        uint32_t index, started, heard;
        uint32_t signatureMask, commandMask;      // Parts held.
        uint32_t signatureDoubt, commandDoubt;    // Parts that came with two contents.
        uint8_t commandCount;                     // 0 until the last part is known.
        uint8_t asked, failed;                    // Requests sent, wrong signatures.
        uint8_t length[commandParts];
        char signature[signatureParts * partChars];
        char commands[partChars * commandParts]; // After the expiry.

        bool complete(uint32_t signatureAll) const;
        void missing(uint32_t signatureAll, char *out) const;
    };

    Batch *batchFor(bool own, const char *sender, uint32_t index, uint32_t now);
    bool mostlyHere(const Batch &batch) const;
    bool verify(const Batch &batch, char *commands, uint32_t &expiry);

    Key key;
    char device[deviceIdSize];
    IndexStore &store;
    unsigned height;
    size_t signatureLength; // Characters.
    uint32_t signatureAll;  // Mask of all signature parts.
    // Batches from stations with the callsign of this device, and from others.
    // Strangers cannot take the place of the owner without using that callsign.
    Batch batches[2] = {};
    uint32_t verifyAfter[2] = {};
    bool verifyWait[2] = {};
    uint8_t scratch[lms::signatureSize(lms::maxHeight)];
};

// The canonical form: upper case, no spaces around it, no "-0".
bool readCall(const char *text, char out[callSize]);

// The public identity of a device: its factory MAC address in 12 hex digits.
// It is unique and no setting changes it.
void writeDeviceId(uint64_t mac, char out[deviceIdSize]);

// The 3 digits of an index, with a terminator.
void writeIndex(uint32_t index, char out[4]);
} // namespace fw::signed_at
