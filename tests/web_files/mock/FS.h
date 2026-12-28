#pragma once
// A file system in memory, for the API of the files.
#include <Arduino.h>
#include <ctime>
#include <map>
#include <memory>
#include <string>

namespace fs {
struct Entry
{
    std::string bytes;
    time_t written = 0;
    bool directory = false;
};
struct FS;
struct File
{
    const std::map<std::string, Entry> *list = nullptr; // Of the root
    std::shared_ptr<size_t> at = std::make_shared<size_t>(0);
    std::string text;
    const Entry *entry = nullptr;

    static inline void (*closing)() = nullptr; // Before an open file is closed.
    operator bool() const { return list || entry; }
    void close()
    {
        if (entry && closing)
            closing();
        *this = {};
    }
    size_t size() const { return entry ? entry->bytes.size() : 0; }
    size_t read(uint8_t *out, size_t size)
    {
        const size_t count = std::min(size, entry->bytes.size() - *at);
        std::memcpy(out, entry->bytes.data() + *at, count);
        *at += count;
        return count;
    }
    bool isDirectory() const { return list || entry->directory; }
    const char *name() const { return text.c_str(); }
    time_t getLastWrite() const { return entry->written; }
    File openNextFile()
    {
        File next;
        if (!list || *at >= list->size())
            return next;
        const auto &found = *std::next(list->begin(), (*at)++);
        next.text = found.first;
        next.entry = &found.second;
        return next;
    }
};
struct FS
{
    std::map<std::string, Entry> files;
    bool exists(const String &path) { return files.count(path.c_str()); }
    File open(const String &path, const char * = "r")
    {
        File file;
        if (path == "/")
            file.list = &files;
        else if (exists(path))
            file.entry = &files.at(path.c_str());
        return file;
    }
    bool remove(const String &path) { return files.erase(path.c_str()); }
};
} // namespace fs
using fs::File;
using fs::FS;
