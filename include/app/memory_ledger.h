#pragma once

#include <cstddef>
#include <cstdint>

// Who has reserved how much RAM, for the page Memory. The owner of a block or of a service
// notes itself once it has it. A call never allocates and never logs, any task may make it.
namespace fw::memory {

// Static object, block of the internal heap, block in PSRAM, or what a start has taken.
enum class Kind : uint8_t { Fixed, Heap, Psram, Estimate };

struct Row
{
    const char *owner;
    uint32_t bytes;
    Kind kind;
};
inline constexpr size_t ledgerRows = 32;

// Sets the row of this owner and kind, 0 bytes removes it. The name has to stay, a literal.
void noteMemory(const char *owner, Kind kind, uint32_t bytes);
// The blocks of one owner, noted as Heap or Psram by where each one is. Nothing without a block.
class Blocks
{
public:
    void add(const void *block, uint32_t bytes);
    void note(const char *owner) const;

private:
    uint32_t internal_ = 0, external_ = 0;
};
// The same for one block.
void noteBlock(const char *owner, const void *block, uint32_t bytes);

// Returns the number of rows.
size_t readMemory(Row (&out)[ledgerRows]);
// The notes that found the table full.
uint32_t memoryNotesRefused();

// Around a start that takes memory out of sight, such as that of WiFi: the free internal
// heap before minus the one after. What is noted as Heap meanwhile and the stacks of
// known size that were made are counted there, not here. Other tasks allocate too.
class Estimate
{
public:
    explicit Estimate(const char *owner, bool starts = true);
    ~Estimate();
    Estimate(const Estimate &) = delete;
    Estimate &operator=(const Estimate &) = delete;

private:
    const char *owner_;
    uint32_t free_ = 0, noted_ = 0, stacks_ = 0;
};

} // namespace fw::memory
