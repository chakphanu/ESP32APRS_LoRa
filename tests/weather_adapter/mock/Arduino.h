#pragma once

#include <cstddef>
#include <cstdint>

class String {
public:
    explicit String(const char *value) : text_(value) {}
    const char *c_str() const { return text_; }

private:
    const char *text_;
};

void *ps_calloc(size_t count, size_t size);
