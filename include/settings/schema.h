#pragma once

#include <cstddef>
#include <cstdint>

// Rules for the settings, without I/O. A group works on a plain copy of its
// settings, the draft. The caller owns the locks, the storage and the hardware.
namespace fw::settings {

enum class Kind : uint8_t { Flag, Number, Text, Secret };
enum class Store : uint8_t { Bool, U8, I8, U16, I32, U32, F32, Chars };
enum class Issue : uint8_t { None, WrongType, OutOfRange, NotAnOption, TooLong, BadText, Missing, TooShort, BadAddress, BadKey, BadPin, FixedPin };

struct Option
{
    float value;
    const char *label; // nullptr shows the number
};

struct Options
{
    const Option *items = nullptr;
    uint8_t count = 0;
    bool contains(double value) const;
};

// What else is true of a field. A row of a table adds up the ones it needs.
enum Trait : uint16_t
{
    Whole = 1,    // no digits after the point
    Drives = 2,   // the limits of other fields depend on this one
    Advanced = 4, // seldom changed, so a page shows it apart from the others
    Hex = 8,      // shown in hexadecimal; narrow() may choose it too
    Call = 16,    // a call sign: 3 or more letters and digits, stored in upper case
    Symbol = 32,  // an APRS symbol: the table or an overlay, then the code
    Ssid = 64,    // of the call sign in the field before; both have at most 9 characters
    Needed = 128, // a text that must not be empty
    Digits = 256, // a text of digits only
    Ip = 512,     // an IPv4 address
    Key = 1024,   // a WireGuard key: 32 bytes in base64
    Pin = 2048,   // a pin of the chip, or -1 for none
    Station = 4096, // like Call, but with the SSID in the same text: "HS5TQA-12"
    HexDigits = 8192, // a text of hexadecimal digits only
    Host = 16384, // the name or address of a server: spaces around it are left out
    Network = 32768, // an IPv4 network, "a.b.c.d/n"
};

struct Field
{
    const char *key;  // the name in JSON, and the key of the label on the page
    const char *unit; // nullptr without a unit
    Kind kind;
    // The widest range, which fits the type; narrow() may reduce it. Of a text the
    // lengths that are allowed besides an empty one; a max of 0 is the size.
    float min, max;
    uint16_t traits;
    Store store;
    uint16_t offset, size; // in the draft
};

// The limits of one field for the values that are in the draft now.
struct Limits
{
    float min, max;
    uint8_t step = 0;   // when present, only multiples of it
    Options options{};  // when present, only these values
    bool active = true; // false: not used with these values, so not checked
    bool hex = false;   // people know the number in hexadecimal
    bool needed = false; // a text must not be empty
    bool factory = false; // a secret that every new device has, so it is none
};

// Where a field is in the live side.
struct Place
{
    uint16_t offset;
    uint16_t stride; // to the same field of the next row of a list
};

struct Group
{
    const Field *fields;
    uint8_t count; // at most maxFields
    uint16_t size; // of the draft, at most maxDraft
    void (*narrow)(unsigned index, const void *draft, Limits &limits) = nullptr;
    // For a draft that is not laid out like the configuration.
    void (*read)(const void *live, void *draft, unsigned row) = nullptr;
    void (*write)(void *live, const void *draft, unsigned row) = nullptr;
    const Place *places = nullptr; // one for each field, when the draft is packed
    // Sets the values that follow from others, before the draft of a client is checked.
    void (*settle)(void *draft) = nullptr;
};
inline constexpr unsigned maxFields = 32, maxDraft = 256;

// A value that a client sent. Null clears a text.
struct Value
{
    enum class Type : uint8_t { Null, Flag, Number, Text } type = Type::Null;
    double number = 0; // also 0 or 1 for a flag
    const char *text = nullptr;
};

// The index of a field, or group.count when there is none.
unsigned find(const Group &group, const char *key);
Limits limitsOf(const Group &group, unsigned index, const void *draft);
double numberOf(const Field &field, const void *draft);
// For Text and Secret. The array may lack its end when a file or an old
// version filled it, so the length counts.
const char *textOf(const Field &field, const void *draft, size_t &length);

// A hostname may have spaces around it, including inside AT quotes.
void trimHost(const char *&text, size_t &length);

// Stores one value in the draft. Nothing is stored on an issue.
Issue assign(const Field &field, void *draft, const Value &value);
// Checks a stored value against the rest of the draft.
Issue check(const Group &group, unsigned index, const void *draft);

// Checks the whole draft after assign(). changed has one bit for each field that
// the client sent, and issues holds their results; the other issues are filled
// in. True when the draft may be saved: no sent value is refused, and no other
// value became invalid through this change. A value that was refused before and
// was not sent does not count, so it stays as it is and keeps its issue.
bool accept(const Group &group, const void *before, const void *draft, uint32_t changed, Issue *issues);

// For groups without a custom reader, relative to the live side of the group.
size_t liveOffset(const Group &group, unsigned index, unsigned row);

// Copy only the fields of the group. Other members of the same struct stay.
// A group whose rows are not one struct each uses the row.
void readLive(const Group &group, const void *live, void *draft, unsigned row = 0);
void writeLive(const Group &group, void *live, const void *draft, unsigned row = 0);
// A number for the values, for a client that wants to know whether they are still the
// same. A secret counts mixed with salt, a random number of this start that nobody is told, so
// the tag says that it was changed but does not help to guess it.
uint32_t tagOf(const Group &group, const void *draft, uint64_t salt);
// Every byte of every value, secrets too.
bool sameValues(const Group &group, const void *one, const void *other);

const char *issueName(Issue issue);

template <typename T> struct StoreOf;
template <size_t N> struct StoreOf<char[N]> { static constexpr Store value = Store::Chars; };
template <> struct StoreOf<bool> { static constexpr Store value = Store::Bool; };
template <> struct StoreOf<uint8_t> { static constexpr Store value = Store::U8; };
template <> struct StoreOf<int8_t> { static constexpr Store value = Store::I8; };
template <> struct StoreOf<uint16_t> { static constexpr Store value = Store::U16; };
template <> struct StoreOf<int32_t> { static constexpr Store value = Store::I32; };
template <> struct StoreOf<uint32_t> { static constexpr Store value = Store::U32; };
template <> struct StoreOf<float> { static constexpr Store value = Store::F32; };

// Type, offset and size of a member, so a table row cannot disagree with it.
#define SETTINGS_MEMBER(type, member)                                                 \
    fw::settings::StoreOf<decltype(type::member)>::value, offsetof(type, member), sizeof(type::member)

} // namespace fw::settings
