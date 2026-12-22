#pragma once

#include <cstddef>

class AsyncWebServerRequest;

namespace fw::web {

// A stored password or key in a form of the old pages. The page never gets the
// value: it shows whether there is one, an empty input keeps it, and a box
// clears it.
struct SecretInput
{
    char text[384];
};
// length is the longest value. attributes go into the tag as they are.
SecretInput secretInput(const char *name, bool set, unsigned length, const char *attributes = "", bool clears = true);

// Stores what such an input sent. Call it under the settings lock. False when the
// value stays as it is.
bool takeSecret(AsyncWebServerRequest *request, const char *name, char *stored, size_t size);

} // namespace fw::web
