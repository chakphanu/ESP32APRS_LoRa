// loadBootConfiguration(): the file system keeps the address of its base path, so the
// path must live as long as the mount. Run with the check for used stack frames.
#include "../../src/config/boot.cpp"
#include <cassert>
#include <cstdio>
#include <cstring>

fs::LITTLEFSFS LITTLEFS;
Configuration config;
static unsigned loads = 0;
static uint8_t flashByte = 0xff;

LoadResult loadConfiguration(const char *, Configuration &)
{
    assert(std::strcmp(LITTLEFS.mountpoint, "/littlefs") == 0);
    ++loads;
    LoadResult result;
    result.loaded = true;
    return result;
}
bool saveConfiguration(const char *, const Configuration &) { return true; }
void defaultConfig(Configuration &) {}
const esp_partition_t *esp_partition_find_first(int, int, const char *)
{
    static const esp_partition_t partition{1024};
    return &partition;
}
int esp_partition_read_raw(const esp_partition_t *, size_t, void *out, size_t length)
{
    std::memset(out, flashByte, length);
    return ESP_OK;
}
namespace fw::signed_at {
bool forgetKey() { return true; }
} // namespace fw::signed_at
namespace fw::settings {
bool initialize(Start) { return true; }
} // namespace fw::settings

int main()
{
    loadBootConfiguration();
    assert(loads == 1 && !LITTLEFS.formatted);
    assert(std::strcmp(LITTLEFS.mountpoint, "/littlefs") == 0);

    // A blank partition is formatted, and keeps its path as well.
    LITTLEFS = fs::LITTLEFSFS{};
    LITTLEFS.mounts = false;
    loadBootConfiguration();
    assert(loads == 2 && LITTLEFS.formatted);
    assert(std::strcmp(LITTLEFS.mountpoint, "/littlefs") == 0);
    std::puts("Boot mount passed");
}
