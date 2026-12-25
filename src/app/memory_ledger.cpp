#include "app/memory_ledger.h"

#include <cstring>
#include <esp_memory_utils.h>
#include <freertos/FreeRTOS.h>

namespace fw::memory {
namespace {

struct Slot
{
    const char *owner; // Null: free.
    uint32_t bytes : 30;
    uint32_t kind : 2;
};
Slot slots[ledgerRows];
uint32_t refused;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

} // namespace

void noteMemory(const char *owner, Kind kind, uint32_t bytes)
{
    portENTER_CRITICAL(&mux);
    Slot *row = nullptr, *empty = nullptr;
    for (Slot &slot : slots)
        if (!slot.owner)
            empty = empty ? empty : &slot;
        else if (Kind(slot.kind) == kind && !std::strcmp(slot.owner, owner))
            row = &slot;
    if (!bytes)
    {
        if (row)
            row->owner = nullptr;
    }
    else if (row || (row = empty))
    {
        row->owner = owner;
        row->bytes = bytes;
        row->kind = uint32_t(kind);
    }
    else
        ++refused;
    portEXIT_CRITICAL(&mux);
}

void Blocks::add(const void *block, uint32_t bytes)
{
    if (block)
        (esp_ptr_external_ram(block) ? external_ : internal_) += bytes;
}

void Blocks::note(const char *owner) const
{
    noteMemory(owner, Kind::Heap, internal_);
    noteMemory(owner, Kind::Psram, external_);
}

void noteBlock(const char *owner, const void *block, uint32_t bytes)
{
    Blocks blocks;
    blocks.add(block, bytes);
    blocks.note(owner);
}

size_t readMemory(Row (&out)[ledgerRows])
{
    size_t count = 0;
    portENTER_CRITICAL(&mux);
    for (const Slot &slot : slots)
        if (slot.owner)
            out[count++] = {slot.owner, slot.bytes, Kind(slot.kind)};
    portEXIT_CRITICAL(&mux);
    return count;
}

uint32_t memoryNotesRefused()
{
    portENTER_CRITICAL(&mux);
    const uint32_t count = refused;
    portEXIT_CRITICAL(&mux);
    return count;
}

} // namespace fw::memory
