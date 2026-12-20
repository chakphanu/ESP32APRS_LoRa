#pragma once
#include "Arduino.h"
#include <algorithm>
#include <functional>
#include <map>

#define FILE_READ "r"
#define FILE_WRITE "w"

struct File
{
    std::string *bytes = nullptr;
    size_t limit = std::string::npos;
    std::function<void()> writeHook;
    bool truncateOnClose = false;

    explicit operator bool() const { return bytes != nullptr; }
    size_t write(const uint8_t *data, size_t len)
    {
        if (writeHook)
            writeHook();
        if (!bytes)
            return 0;
        len = std::min(len, limit - bytes->size());
        bytes->append(reinterpret_cast<const char *>(data), len);
        return len;
    }
    size_t size() const { return bytes ? bytes->size() : 0; }
    void flush() {}
    void close()
    {
        if (bytes && truncateOnClose && !bytes->empty())
            bytes->pop_back();
        bytes = nullptr;
    }
};

namespace fs {
struct LITTLEFSFS
{
    std::map<String, String> files;
    std::function<void()> onOpen, onWrite, onRename, onRemove, onFormat;
    String failOpen;
    size_t writeLimit = std::string::npos;
    bool failRename = false, failFormat = false, truncateOnClose = false;
    size_t capacity = 100000;

    size_t totalBytes() const { return capacity; }
    size_t usedBytes() const
    {
        size_t size = 0;
        for (const auto &entry : files)
            size += entry.second.size();
        return size;
    }
    bool exists(const String &path) const { return files.count(path); }
    File open(const String &path, const char *mode = FILE_READ)
    {
        if (onOpen)
            onOpen();
        if (mode[0] == 'r')
        {
            if (!exists(path))
                return {};
            return {&files.at(path), std::string::npos, {}, false};
        }
        if (failOpen == path)
            return {};
        files[path].clear();
        return {&files.at(path), writeLimit, onWrite, truncateOnClose};
    }
    bool remove(const String &path)
    {
        if (onRemove)
            onRemove();
        return files.erase(path) != 0;
    }
    bool rename(const String &from, const String &to)
    {
        if (onRename)
            onRename();
        if (failRename || !exists(from))
            return false;
        files[to] = files.at(from);
        files.erase(from);
        return true;
    }
    bool format()
    {
        if (onFormat)
            onFormat();
        if (failFormat)
            return false;
        files.clear();
        return true;
    }
};
}
extern fs::LITTLEFSFS LITTLEFS;
