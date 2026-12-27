#pragma once
#include <algorithm>
#include <map>
#include <string>
#include <cstring>
#include <vector>

constexpr bool FILE_READ = false, FILE_WRITE = true;
struct File
{
    std::string *data;
    size_t pos = 0;
    size_t limit = std::string::npos;
    bool corruptOnFlush = false;
    std::vector<size_t> *writeSizes = nullptr;
    size_t readable = std::string::npos; // The flash gives an error from here on.
    size_t failOnceAt = std::string::npos;
    explicit operator bool() const { return data != nullptr; }
    size_t size() const { return data->size(); }
    size_t available() const { return size() - pos; }
    void seek(size_t offset) { pos = offset; }
    size_t read(uint8_t *out, size_t n)
    {
        n = pos >= readable ? 0 : std::min(n, std::min(available(), readable - pos));
        memcpy(out, data->data() + pos, n);
        pos += n;
        return n;
    }
    int read()
    {
        if (pos == failOnceAt)
        {
            failOnceAt = std::string::npos;
            return -1;
        }
        return available() && pos < readable ? (unsigned char)(*data)[pos++] : -1;
    }
    size_t readBytes(char *out, size_t n) { return read((uint8_t *)out, n); }
    size_t write(const uint8_t *src, size_t n)
    {
        if (writeSizes) writeSizes->push_back(n);
        n = std::min(n, limit - size());
        data->append((const char *)src, n);
        return n;
    }
    size_t write(uint8_t c) { return write(&c, 1); }
    void flush()
    {
        if (corruptOnFlush && !data->empty()) data->back() = '!';
    }
    void close() {}
};

namespace fs {
struct LITTLEFSFS
{
    std::map<std::string, std::string> files;
    std::map<std::string, std::vector<size_t>> writeSizes;
    size_t limit = std::string::npos;
    bool failRename = false;
    std::string limitedPath;
    std::string failWriteOpen;
    std::string failReadOpen;
    std::map<std::string, size_t> readable;
    std::string corruptOnFlush;
    std::string transientRead;
    std::string failStat;
    bool exists(const char *name) { return failReadOpen != name && files.count(name); }
    bool confirmedMissing(const char *name) { return failStat != name && !files.count(name); }
    File open(const char *name, bool writing = false)
    {
        if (!writing && !files.count(name)) return {nullptr};
        if (writing && failWriteOpen == name) return {nullptr};
        if (!writing && failReadOpen == name) return {nullptr};
        File file{&files[name]};
        if (!writing && transientRead == name)
        {
            file.failOnceAt = 8;
            transientRead.clear();
        }
        if (!writing && readable.count(name)) file.readable = readable.at(name);
        if (writing)
        {
            file.data->clear();
            file.writeSizes = &writeSizes[name];
            file.writeSizes->clear();
            if (limitedPath.empty() || limitedPath == name) file.limit = limit;
            file.corruptOnFlush = corruptOnFlush == name;
        }
        return file;
    }
    bool failRemove = false;
    bool remove(const char *name) { return !failRemove && files.erase(name); }
    bool rename(const char *from, const char *to)
    {
        if (failRename || !exists(from)) return false;
        files[to] = files.at(from);
        return files.erase(from);
    }
};
}
