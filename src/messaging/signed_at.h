#pragma once

#include "batch_sender.h"
#include "command_mode.h"
#include "signed_session.h"
#include <string_view>

// Connects the signed command core to flash, messages, radio and AT commands,
// and gives the web pages what they need. See docs/firmware/signed-at.md.
namespace fw::signed_at {
// For handleIncomingAPRS(). number is empty if the message has none. Chat: not
// ours. Dropped: do not acknowledge it.
Receiver::Taken offer(std::string_view sender, std::string_view text, std::string_view number);
// taskAPRS calls this in every loop.
void service();

// ---- For the web pages, from any task. ----

enum class Upload : uint8_t
{
    Ok,
    BadLine,     // Not the line that "signed_at.py export" prints.
    Full,        // This device has had 16 keys. Only erasing NVS makes room.
    FlashFailed, // Not read or not written. The present key stays in use.
    FactoryPassword, // See mayAllow().
};
Upload uploadKey(const char *line);

// For a return to the factory settings: the key of the former owner must not work
// for the next one. The numbers of its used signatures stay, so an old batch does
// not run when the key comes back. False if the flash fails.
bool forgetKey();

// False while the web password is the factory one or empty. Then anybody in the
// network could store a key or let commands run.
bool mayAllow();
enum class Switched : uint8_t
{
    Ok,
    FactoryPassword,
    OnTrial,  // A signed one, which another mode would end. An unsigned one ends at once.
    NotSaved, // In use, but only until the next restart.
    NotAgreed,
};
// agreed: the user was told that any station can command the device, and wants
// it. Only Insecure needs that.
Switched setMode(CommandMode mode, bool agreed = false);

struct Info
{
    char device[deviceIdSize]; // For --device. Public.
    enum class Store : uint8_t { Empty, Ready, Failed } store;
    char keyId[9];             // The first 8 digits, as "signed_at.py status" shows them.
    uint32_t next, total;      // Signatures used and possible. next in base 32 is the next batch number.
    Session::Status trial;
};
Info info();

// target may be empty if the text has whole packets. pace is in milliseconds.
PasteError sendPasted(const char *text, size_t size, const char *target, uint32_t pace, unsigned &line);
// The line of "signed_at.py confirm" for the batch that was sent last. Call it
// only when the user says that the device answered with its new settings.
PasteError sendConfirmation(const char *text, size_t size);
void cancelSending();
struct Sending
{
    BatchSender::Progress progress; // Its answer points to the copy below.
    char target[callSize], answer[replyChars + 1];
};
void sending(Sending &out);
} // namespace fw::signed_at
