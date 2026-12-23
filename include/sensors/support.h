#pragma once

#include <stdint.h>

namespace fw::sensor {

// False for a port whose family is not in this product, and for a number that this
// firmware does not have. A row there keeps its settings. It takes no bus, pin or
// transaction and has no value, which is not the same as a read that failed.
bool portSupported(uint8_t port);

// What a form needs to know about one family of inputs.
struct InputFamily {
    uint8_t ports[2];
    uint8_t portCount;
    const char *address; // The kind, by its word in product/catalog.toml.
    uint16_t usual;      // The address of a new row, 0: none.
    uint16_t lowest;     // The addresses that work, both 0: no limit here.
    uint16_t highest;
    bool supported;      // False: this product does not have the family.
};

// Every family of the catalog, also those that are left out. The index is below the count.
unsigned inputFamilyCount();
InputFamily inputFamily(unsigned index);

} // namespace fw::sensor
