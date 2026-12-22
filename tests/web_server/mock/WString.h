#pragma once
#include <strings.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

// The part of the Arduino String that the web server library uses. Every byte
// held by all strings is counted.
class __FlashStringHelper;
class String
{
public:
    static inline size_t held = 0, peak = 0;

    String() = default;
    String(const char *text) : text_(text ? text : "") { count(); }
    String(const char *text, size_t length) : text_(text, length) { count(); }
    String(const String &other) : text_(other.text_) { count(); }
    explicit String(char c) : text_(1, c) { count(); }
    explicit String(size_t value) : text_(std::to_string(value)) { count(); }
    explicit String(unsigned value) : text_(std::to_string(value)) { count(); }
    ~String() { held -= counted_; }
    String &operator=(const String &other)
    {
        text_ = other.text_;
        count();
        return *this;
    }

    explicit operator bool() const { return true; }
    const char *c_str() const { return text_.c_str(); }
    size_t length() const { return text_.size(); }
    bool reserve(size_t) { return true; }
    bool concat(const char *text) { return add(text, std::strlen(text)); }
    bool concat(char c) { return add(&c, 1); }
    bool concat(const String &other) { return add(other.c_str(), other.length()); }
    bool concat(const char *text, size_t length) { return add(text, length); }
    String &operator+=(char c) { concat(c); return *this; }
    String &operator+=(const char *text) { concat(text); return *this; }
    String &operator+=(const String &other) { concat(other); return *this; }
    friend String operator+(String a, const String &b) { return a += b; }
    char charAt(size_t i) const { return (*this)[i]; }
    char operator[](size_t i) const { return i < length() ? text_[i] : 0; }
    char &operator[](size_t i) { return text_[i]; }
    bool operator==(const String &other) const { return text_ == other.text_; }
    bool operator!=(const String &other) const { return text_ != other.text_; }
    bool operator<(const String &other) const { return text_ < other.text_; }
    bool equals(const String &other) const { return text_ == other.text_; }
    bool equalsIgnoreCase(const String &other) const { return !strcasecmp(c_str(), other.c_str()); }
    bool startsWith(const String &part) const { return !text_.compare(0, part.length(), part.text_); }
    bool endsWith(const String &part) const
    {
        return length() >= part.length() && !text_.compare(length() - part.length(), part.length(), part.text_);
    }
    void toLowerCase() { for (char &c : text_) c = char(tolower(c)); }
    int indexOf(char c, size_t from = 0) const { return found(text_.find(c, from)); }
    int indexOf(const String &part, size_t from = 0) const { return found(text_.find(part.text_, from)); }
    int lastIndexOf(char c) const { return found(text_.rfind(c)); }
    int lastIndexOf(const String &part) const { return found(text_.rfind(part.text_)); }
    String substring(size_t from) const { return substring(from, length()); }
    String substring(size_t from, size_t to) const
    {
        if (from > to)
            std::swap(from, to);
        return from >= length() ? String() : String(c_str() + from, std::min(to, length()) - from);
    }
    void replace(const String &old, const String &now)
    {
        for (size_t at = 0; (at = text_.find(old.text_, at)) != std::string::npos; at += now.length())
            text_.replace(at, old.length(), now.text_);
        count();
    }
    void trim()
    {
        const size_t first = text_.find_first_not_of(" \t\r\n");
        text_ = first == std::string::npos ? "" : text_.substr(first, text_.find_last_not_of(" \t\r\n") - first + 1);
        count();
    }
    long toInt() const { return std::atol(c_str()); }

private:
    static int found(size_t at) { return at == std::string::npos ? -1 : int(at); }
    bool add(const char *text, size_t length)
    {
        text_.append(text, length);
        count();
        return true;
    }
    void count()
    {
        held += text_.size() - counted_;
        counted_ = text_.size();
        peak = std::max(peak, held);
    }
    std::string text_;
    size_t counted_ = 0;
};
