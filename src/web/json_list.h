#pragma once

#include "api_reply.h"
#include <algorithm>
#include <cstring>
#include <memory>

namespace fw::web {

// A list that goes out row by row, so the device never holds the whole answer.
class JsonList
{
public:
    virtual ~JsonList() = default;

    size_t fill(uint8_t *out, size_t capacity)
    {
        size_t used = 0;
        while (used < capacity && (sent_ < length_ || next()))
        {
            const size_t count = std::min(capacity - used, length_ - sent_);
            std::memcpy(out + used, text_ + sent_, count);
            used += count;
            sent_ += count;
        }
        return used;
    }

protected:
    // text has room for one character and the longest row. Now it holds the start of the
    // answer, up to the bracket of the list.
    explicit JsonList(char *text) : text_(text) {}
    // Writes the next row and returns its length, or 0 after the last one.
    virtual size_t row(char *out) = 0;

private:
    enum class Part : uint8_t { Start, FirstRow, Rows, Done };

    bool next()
    {
        sent_ = length_ = 0;
        if (part_ == Part::Done)
            return false;
        if (part_ == Part::Start)
        {
            part_ = Part::FirstRow;
            length_ = std::strlen(text_);
            return true;
        }
        const size_t comma = part_ == Part::Rows;
        part_ = Part::Rows;
        length_ = row(text_ + comma);
        if (!length_)
        {
            part_ = Part::Done;
            length_ = std::strlen(std::strcpy(text_, "]}"));
        }
        else if (comma)
        {
            text_[0] = ',';
            ++length_;
        }
        return true;
    }

    char *const text_;
    size_t length_ = 0, sent_ = 0;
    Part part_ = Part::Start;
};

inline void sendList(AsyncWebServerRequest *request, const std::shared_ptr<JsonList> &list)
{
    // It lives until the response has sent its last byte.
    AsyncWebServerResponse *response = request->beginChunkedResponse(
        "application/json", [list](uint8_t *out, size_t capacity, size_t) { return list->fill(out, capacity); });
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

} // namespace fw::web
