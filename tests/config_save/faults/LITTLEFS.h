#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>

// A file system like LittleFS: what is written gets into the file at a flush or close,
// which report no error, and until then the file keeps its old content. Every step that
// changes something can fail, and the power can go before it.
constexpr bool FILE_READ = false, FILE_WRITE = true;
using Files = std::map<std::string, std::string>;

struct Disk
{
    Files files, atCut;
    unsigned step = 0, cutAt = 0, failAt = 0, failures = 1;
    bool keepsPart = false; // A failed write leaves its first part in the file.
    bool works()
    {
        if (++step == cutAt)
            atCut = files;
        return !failAt || step < failAt || step - failAt >= failures;
    }
};
inline Disk disk;

class File
{
    struct Open
    {
        std::string name, bytes;
        bool writing, dirty, lost = false;
        size_t pos = 0;
    };
    std::shared_ptr<Open> file;

public:
    File() = default;
    File(const std::string &name, bool writing)
        : file(new Open{name, writing ? "" : disk.files.at(name), writing, writing}) {}
    explicit operator bool() const { return static_cast<bool>(file); }
    size_t size() const { return file->bytes.size(); }
    size_t available() const { return size() - file->pos; }
    void seek(size_t to) { file->pos = to; }
    size_t read(uint8_t *out, size_t n)
    {
        n = std::min(n, available());
        std::memcpy(out, file->bytes.data() + file->pos, n);
        file->pos += n;
        return n;
    }
    int read() { return available() ? static_cast<unsigned char>(file->bytes[file->pos++]) : -1; }
    size_t readBytes(char *out, size_t n) { return read(reinterpret_cast<uint8_t *>(out), n); }
    size_t write(const uint8_t *from, size_t n)
    {
        if (!disk.works())
        {
            file->lost = !disk.keepsPart;
            n /= 2;
        }
        file->bytes.append(reinterpret_cast<const char *>(from), n);
        file->dirty = true;
        return n;
    }
    size_t write(uint8_t byte) { return write(&byte, 1); }
    void flush()
    {
        if (file->writing && file->dirty && disk.works() && !file->lost)
        {
            disk.files[file->name] = file->bytes;
            file->dirty = false;
        }
    }
    void close() { flush(); }
};

namespace fs
{
struct LITTLEFSFS
{
    bool confirmedMissing(const char *name) { return !disk.files.count(name); }
    bool exists(const char *name) { return disk.files.count(name); }
    File open(const char *name, bool writing = false)
    {
        if (writing ? !disk.works() : !exists(name))
            return {};
        if (writing)
            disk.files.emplace(name, "");
        return {name, writing};
    }
    bool remove(const char *name) { return disk.works() && disk.files.erase(name); }
    bool rename(const char *from, const char *to)
    {
        if (!exists(from) || !disk.works())
            return false;
        disk.files[to] = disk.files.at(from);
        return disk.files.erase(from);
    }
};
} // namespace fs
