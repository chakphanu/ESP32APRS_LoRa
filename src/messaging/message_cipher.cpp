#include "message_cipher.h"
#include "message_text.h"
#include <MD5Builder.h>
#include <mbedtls/aes.h>
#include <mbedtls/base64.h>
#include <cstring>

namespace fw::messages {

namespace {

constexpr size_t blockSize = 16;

uint8_t hexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return 0;
}

bool makeIv(std::string_view sender, uint16_t id, uint8_t (&iv)[blockSize])
{
    char seed[40];
    fw::aprs::LineWriter line(seed, sizeof(seed));
    line.append(trim(sender)).format("_%u", unsigned(id));
    if (!line.ok())
        return false;
    MD5Builder md5;
    md5.begin();
    md5.add(static_cast<const char *>(seed));
    md5.calculate();
    md5.getBytes(iv);
    return true;
}

// mbedtls allows the same buffer for input and output.
bool cbc(int mode, const MessageKey &key, uint8_t (&iv)[blockSize], uint8_t *data, size_t length)
{
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    const int ready = mode == MBEDTLS_AES_ENCRYPT ? mbedtls_aes_setkey_enc(&aes, key.bytes, 128)
                                                  : mbedtls_aes_setkey_dec(&aes, key.bytes, 128);
    const bool done = !ready && !mbedtls_aes_crypt_cbc(&aes, mode, length, iv, data, data);
    mbedtls_aes_free(&aes);
    return done;
}

} // namespace

bool parseKey(const char *text, MessageKey &key)
{
    if (strlen(text) != 2 * sizeof(key.bytes))
        return false;
    for (size_t i = 0; i < sizeof(key.bytes); ++i)
        key.bytes[i] = hexDigit(text[2 * i]) << 4 | hexDigit(text[2 * i + 1]);
    return true;
}

size_t encryptText(std::string_view text, const MessageKey &key, std::string_view sender, uint16_t id,
                   char *out, size_t capacity)
{
    if (!out || !capacity)
        return 0;
    out[0] = '\0';
    // Room for the longest text whose base64 form still fits a TNC2 line.
    uint8_t data[224];
    const size_t padding = blockSize - text.size() % blockSize;
    const size_t length = text.size() + padding;
    uint8_t iv[blockSize];
    if (length > sizeof(data) || !makeIv(sender, id, iv))
        return 0;
    memcpy(data, text.data(), text.size());
    memset(data + text.size(), int(padding), padding);
    size_t written = 0;
    if (!cbc(MBEDTLS_AES_ENCRYPT, key, iv, data, length) ||
        mbedtls_base64_encode(reinterpret_cast<uint8_t *>(out), capacity, &written, data, length))
    {
        out[0] = '\0';
        return 0;
    }
    return written;
}

size_t decryptText(std::string_view base64, const MessageKey &key, std::string_view sender, uint16_t id,
                   char *out, size_t capacity)
{
    if (!out || !capacity)
        return 0;
    out[0] = '\0';
    uint8_t *data = reinterpret_cast<uint8_t *>(out);
    size_t length = 0;
    uint8_t iv[blockSize];
    // Decode and decrypt in place. The padding leaves room for the NUL.
    const bool valid = !mbedtls_base64_decode(data, capacity, &length,
                                              reinterpret_cast<const uint8_t *>(base64.data()), base64.size()) &&
                       length && length % blockSize == 0 && makeIv(sender, id, iv) &&
                       cbc(MBEDTLS_AES_DECRYPT, key, iv, data, length);
    const uint8_t padding = valid ? data[length - 1] : 0;
    bool padded = padding && padding <= blockSize;
    for (size_t i = 0; padded && i < padding; ++i)
        padded = data[length - 1 - i] == padding;
    const size_t text = padded ? length - padding : 0;
    out[text] = '\0';
    return text;
}

} // namespace fw::messages
