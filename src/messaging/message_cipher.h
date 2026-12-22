#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

// AES-128-CBC with a shared key and base64, as the original firmware sends it.
// The IV is the MD5 of "CALL_number", so it is not a secret. Nothing here
// proves who sent a message.
namespace fw::messages {

struct MessageKey
{
    uint8_t bytes[16];
};

// 32 hexadecimal digits. Anything shorter is refused; other characters count
// as zero, as they always have.
bool parseKey(const char *text, MessageKey &key);

// Both write a NUL terminated result into storage of the caller and return its
// length, or zero with an empty result on failure.
size_t encryptText(std::string_view text, const MessageKey &key, std::string_view sender, uint16_t id,
                   char *out, size_t capacity);
size_t decryptText(std::string_view base64, const MessageKey &key, std::string_view sender, uint16_t id,
                   char *out, size_t capacity);

} // namespace fw::messages
