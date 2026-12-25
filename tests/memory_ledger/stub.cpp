// For the tests of other parts: nothing is noted.
#include "app/memory_ledger.h"

namespace fw::memory {
void noteMemory(const char *, Kind, uint32_t) {}
void Blocks::add(const void *, uint32_t) {}
void Blocks::note(const char *) const { (void)internal_, (void)external_; }
void noteBlock(const char *, const void *, uint32_t) {}
Estimate::Estimate(const char *, bool) : owner_(nullptr) {}
Estimate::~Estimate() { (void)owner_, (void)free_, (void)noted_, (void)stacks_; }
} // namespace fw::memory
